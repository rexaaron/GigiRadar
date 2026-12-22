"""Native test fixtures for the renderer. The interactive simulator runs WebAssembly."""
from concurrent.futures import ThreadPoolExecutor
import layers, reports
air_pool=ThreadPoolExecutor(max_workers=1)
import json, math, re, subprocess, time
from pathlib import Path
from threading import Lock
import requests

ROOT = Path(__file__).resolve().parents[1]
CENTERS = dict(LHR=(51.47,-0.4543), TIA=(41.4147,19.7206), JFK=(40.6413,-73.7781),
               SFO=(37.6213,-122.379), AMS=(52.31,4.7683), DXB=(25.2532,55.3657))
cache = {}
lock = Lock()
last_request = 0

def clean(value, size):
    return re.sub('[^A-Z0-9-]', '', str(value or '').upper())[:size] or '---'

# Type designators describe airframes, not the operator on a specific flight.
AIRLINER = re.compile(
    r'A(?:3[0-5][0-9A-Z]|38[08]|19N|20N|21N|22[013]|BC)|'
    r'B(?:7[0-9A-Z]{2}|3[789]M|B[12]J|CS[13])|'
    r'E(?:1[79][05]|7[05][LS]|19[05]|29[05]|[79][05]E)|'
    r'CRJ[1279X]|AT[457][2356]|DH8[ABCD]|MD[89][0-9]|F(?:70|100)|SU95|C919|B190')
GENERAL = re.compile(
    r'C(?:1[45678][0-9A-Z]|19[05]|2[01][0-9]|25[A-C]|3[0-9]{2}|4[0-9]{2}|[567][0-9A-Z]{2}|82R)|'
    r'P(?:A[0-9A-Z]{2}|28[A-Z]|32[A-Z]|46[A-Z]|C12|C24)|SR2[02]|S22T|DA[246][0-9]|'
    r'BE[0-9A-Z]{2}|B350|B200|TBM[789]|M20[A-Z]|[GL]J[0-9]{2}|GL[FEX][0-9A-Z]|'
    r'FA[0-9A-Z]{2}|RV[0-9A-Z]{1,2}|DR40|SF50|EPIC|PIVI')

def kind(t, category):
    if category=='A7' or t in {'EC35','EC45','H145','R44','R22','B06','AS50','A139','S76'}: return 2
    if AIRLINER.fullmatch(t): return 0
    if GENERAL.fullmatch(t): return 1
    return 3


def fetch(center,zoom):
    lat,lon = center
    # Query the far corner of the current view, with a projection margin.
    radius = max(1,math.ceil(156*21640*math.cos(math.radians(lat))/(256*2**zoom)))
    key = (center,radius)
    global last_request
    with lock:
        old=cache.get(key)
        if old and time.time()-old['checked']<15: return old
        time.sleep(max(0,1.1-(time.monotonic()-last_request)))
        last_request=time.monotonic()
        try:
            result=requests.get(f'https://api.adsb.lol/v2/lat/{lat}/lon/{lon}/dist/{radius}',timeout=7)
            result.raise_for_status()
            raw=result.json()
            stamp=float(raw['now'])
            if stamp>1e11: stamp/=1000
            cache[key]=dict(aircraft=raw['ac'],stamp=stamp,checked=time.time(),error=False)
        except (requests.RequestException,ValueError,TypeError,KeyError):
            if not old: return dict(aircraft=[],stamp=0,error=True)
            old.update(error=True,checked=time.time())
        if len(cache)>40: cache.pop(next(iter(cache)))
        return cache[key]


def visible(data,center,zoom):
    x0,y0=layers.origin(center,zoom)
    planes=[]
    for ac in data['aircraft']:
        if ac.get('alt_baro')=='ground' or (ac.get('seen_pos') or 0)>60: continue
        if ac.get('lat') is None or ac.get('lon') is None: continue
        xx,yy=layers.project(ac['lat'],ac['lon'],zoom)
        world=256*2**zoom
        x,y=(round(xx)-x0+world//2)%world-world//2,round(yy)-y0
        if not (0<=x<240 and 0<=y<layers.MAP_SIZE[1]): continue
        def number(key,default=-1):
            v=ac.get(key)
            return round(v) if isinstance(v,(int,float)) and math.isfinite(v) else default
        t=clean(ac.get('t'),8)
        ident=clean(ac.get('hex'),10)
        planes.append([clean(ac.get('flight') or ident,10),t,number('alt_baro'),number('gs'),
                       number('track',0)%360,x,y+layers.TOP,kind(t,ac.get('category')),ident])
    planes.sort(key=lambda p: (p[5]-120)**2+(p[6]-layers.TOP-layers.MAP_SIZE[1]//2)**2)
    return planes[:256]


def packet(metadata,body):
    header=json.dumps(metadata).encode()
    return len(header).to_bytes(4,'little')+header+body


def map_center(code,args):
    lat,lon=CENTERS.get(code,(None,None))
    lat=float(args.get('lat',[lat])[0])
    lon=float(args.get('lon',[lon])[0])
    if not (-85<=lat<=85 and -180<=lon<=180): raise ValueError('Coordinates')
    return lat,lon


def weather_screen(station,page,units="aviation"):
    pair=reports.reports(station)
    fields=reports.decode(pair[0][2],units) if len(pair[0])>2 else ['--','Observation unavailable']+['--']*6
    pair=[item[:2] for item in pair]
    raw='\n'.join([f'WXREPORT {station} {page}']+[v for item in pair for v in item]+fields)+'\n'
    result=subprocess.check_output([ROOT/'.tools/frame'],input=raw.replace('°','\x7f').encode('ascii','replace'),timeout=5)
    pages=int.from_bytes(result[:4],'little')
    return packet(dict(station=station,pages=pages,page=min(page,pages-1),reports=pair,fields=fields),result[4:])


def make_frame(code,zoom,weather,args):
    center=map_center(code,args)
    pending=air_pool.submit(fetch,center,zoom)
    rgb,status=layers.render(center,zoom,weather)
    data=pending.result()
    planes=visible(data,center,zoom)
    follow=args.get('follow',[''])[0]
    index=int(args.get('index',['0'])[0]) % max(1,len(planes))
    index=next((i for i,p in enumerate(planes) if p[-1]==follow),index)
    live=not data['error'] and abs(time.time()-data['stamp'])<90
    wx="N/A" if weather else "WX"
    lines=[f'{code} {len(planes)} {index} {int(live)} {wx} {int(status["map"])} {zoom}']
    lines.extend(' '.join(map(str,p[:-1])) for p in planes)
    raw=('\n'.join(lines)+'\n').encode()+rgb
    body=subprocess.check_output([ROOT/'.tools/frame'],input=raw,timeout=3)
    if len(body)!=240*320*2: raise ValueError('frame size')
    metadata=dict(index=index,live=live,stamp=data['stamp'],layers=status,
                             planes=[[p[5],p[6],p[-1],p[7]] for p in planes])
    return packet(metadata,body)


if __name__ == '__main__':
    # Keep the original entry point pointed at the same browser build.
    from web import Handler, ThreadingHTTPServer
    ThreadingHTTPServer(('127.0.0.1',8765),Handler).serve_forever()
