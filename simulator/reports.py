"""Station-specific NOAA Aviation Weather Center reports."""
from datetime import datetime, timezone
from concurrent.futures import ThreadPoolExecutor
from threading import Lock
from functools import lru_cache
import time
import re
import requests

STATIONS = dict(LHR='EGLL',TIA='LATI',JFK='KJFK',SFO='KSFO',AMS='EHAM',DXB='OMDB')
pool = ThreadPoolExecutor(max_workers=2)
locks = dict(metar=Lock(),taf=Lock())
last = dict(metar=0.,taf=0.)


def decode(row,units='aviation'):
    """Format the observation fields supplied by AWC independently of TAF text."""
    missing='--'
    def temperature(value):
        if value is None: return missing
        if units=='us': return f'{round(value*1.8+32,1):g} °F'
        return f'{value:g} °C'
    def speed(value):
        return str(round(value*1.852 if units=='metric' else value))

    direction=row.get('wdir')
    wind=row.get('wspd')
    wind_text=missing
    if wind==0: wind_text='Calm'
    elif wind is not None:
        heading=f'{direction:03d}°' if isinstance(direction,int) else str(direction or '---')
        gust=row.get('wgst')
        wind_text=heading+' '+speed(wind)+('G'+speed(gust) if gust else '')+(' km/h' if units=='metric' else ' kt')

    raw=row.get('rawOb','').split(' RMK')[0]
    vis=row.get('visib')
    visibility=missing
    if 'CAVOK' in raw or '9999' in raw.split():
        visibility='10+ km' if units=='metric' else '6+ SM'
    elif vis is not None:
        if units=='metric':
            try:
                visibility=f'{float(str(vis).rstrip("+"))*1.609344:.1f}'+('+' if '+' in str(vis) else '')+' km'
            except ValueError:
                visibility=f'{vis} SM'
        else: visibility=f'{vis} SM'

    alt=row.get('altim')
    pressure=missing if not alt else (f'{alt/33.86389:.2f} inHg' if units=='us' else f'{alt:.0f} hPa')
    layers=row.get('clouds') or []
    ceiling=[c['base'] for c in layers if c.get('cover') in ('OVC','BKN','VV') and c.get('base') is not None]
    if row.get('vertVis') is not None: ceiling.append(row['vertVis'])
    ceiling_text=missing
    if ceiling:
        height=min(ceiling)
        ceiling_text=f'{round(height*.3048):,} m' if units=='metric' else f'{height:,} ft'
    elif 'CAVOK' in raw or row.get('cover') in ('CLR','SKC','FEW','SCT','NSC','NCD'):
        ceiling_text='None reported'

    sky={'BKN':'Broken clouds','OVC':'Overcast','FEW':'Few clouds','SCT':'Scattered clouds',
         'CLR':'Clear','SKC':'Clear','NSC':'No significant cloud','VV':'Sky obscured','NCD':'No cloud detected'}
    wx={'RA':'Rain','DZ':'Drizzle','SN':'Snow','TS':'Thunderstorm','TSRA':'Thunderstorm with rain',
        'FG':'Fog','BR':'Mist','HZ':'Haze','SHRA':'Rain showers','SHSN':'Snow showers',
        'FZRA':'Freezing rain','FZDZ':'Freezing drizzle','FU':'Smoke','PL':'Ice pellets'}
    phrase=sky.get(row.get('cover'),'CAVOK' if 'CAVOK' in raw else 'Sky not reported')
    codes=row.get('wxString','') or ''
    if codes:
        code=codes.split()[0]
        intensity={'-':'Light ','+':'Heavy '}.get(code[0],'')
        event=wx.get(code.lstrip('+-'))
        phrase=(intensity+event.lower() if intensity else event) if event else codes
    return [row.get('fltCat') or '--',phrase,wind_text,visibility,temperature(row.get('temp')),
            temperature(row.get('dewp')),pressure,ceiling_text]


def parse(product,station,rows,now):
    row=next((r for r in rows if r.get('icaoId')==station),None)
    if not row:
        return ('NO REPORT','NO REPORT AVAILABLE FOR THIS STATION')
    metar=product=='metar'
    stamp=int(row['obsTime']) if metar else int(datetime.fromisoformat(row['issueTime'].replace('Z','+00:00')).timestamp())
    expired=now-stamp>5400 if metar else now>=int(row['validTimeTo'])
    state=('OLD ' if metar else 'EXPIRED ') if expired else ('OBS ' if metar else 'ISSUED ')
    state+=datetime.fromtimestamp(stamp,timezone.utc).strftime('%d %H:%M UTC')
    raw=' '.join(row['rawOb' if metar else 'rawTAF'].upper().split())
    if not raw or len(raw)>4096: raise ValueError('Invalid report')
    return (state,raw,row) if metar else (state,raw)


@lru_cache(maxsize=64)
def get(product,station,bucket):
    with locks[product]:
        time.sleep(max(0,1.1-(time.monotonic()-last[product])))
        last[product]=time.monotonic()
        try:
            r=requests.get('https://aviationweather.gov/api/data/'+product,
                params={'ids':station,'format':'json'},timeout=7,
                headers={'User-Agent':'GigiRadar/1.0 desktop simulator'})
            r.raise_for_status()
            return parse(product,station,[] if r.status_code==204 else r.json(),time.time())
        except (requests.RequestException,ValueError,TypeError,KeyError,AttributeError):
            return 'OFFLINE','REPORT UNAVAILABLE. RETRY LATER.'


def reports(station):
    if not re.fullmatch('[A-Z]{4}',station): raise ValueError('Invalid ICAO')
    tasks=[pool.submit(get,product,station,int(time.time()/180)) for product in ('metar','taf')]
    return [task.result() for task in tasks]
