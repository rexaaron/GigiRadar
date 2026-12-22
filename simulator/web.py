"""Loopback transport for the browser firmware. All application logic lives in C++."""
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit,parse_qs
import os,re,time,requests,json
from threading import Lock
from tempfile import NamedTemporaryFile

ROOT=Path(__file__).resolve().parents[1]
ASSETS={'/':('simulator/index.html','text/html; charset=utf-8'),'/Inter.ttf':('fonts/Inter.ttf','font/ttf'),
        '/firmware.js':('.tools/web/firmware.js','text/javascript'),'/firmware.wasm':('.tools/web/firmware.wasm','application/wasm')}
FEEDS=re.compile(r'https://(?:'
    r'api\.adsbdb\.com/v0/aircraft/[A-F0-9]{6}|'
    r'(?:www\.)?airport-data\.com/images/aircraft/thumbnails/\d{3}/\d{3}/\d{9}\.jpg|'
    r'opendata\.adsb\.fi/api/v3/lat/-?\d{1,2}\.\d{5}/lon/-?\d{1,3}\.\d{5}/dist/\d{1,3}|'
    r'opensky-network\.org/api/states/all\?lamin=-?\d{1,2}\.\d{5}&lomin=-?\d{1,3}\.\d{5}&lamax=-?\d{1,2}\.\d{5}&lomax=-?\d{1,3}\.\d{5}|'
    r'auth\.opensky-network\.org/auth/realms/opensky-network/protocol/openid-connect/token|'
    r'api\.open-meteo\.com/v1/forecast\?latitude=-?\d{1,2}\.\d{5}&longitude=-?\d{1,3}\.\d{5}&current=temperature_2m,relative_humidity_2m,precipitation,cloud_cover|'
    r'(?:maps\.geoapify\.com/v1/tile/osm-bright|tiles\.stadiamaps\.com/tiles/alidade_smooth|api\.thunderforest\.com/outdoors)/(?:[0-9]|1[0-4])/\d{1,5}/\d{1,5}\.png|'
    r'vrs-standing-data\.adsb\.lol/routes/[A-Z0-9]{2}/[A-Z0-9]{3,8}\.json|'
    r'(?:hexdb\.io/api/v2/routes|api\.adsbdb\.com/v0/callsign)/[A-Z0-9]{3,8}|'
    r'hexdb\.io/(?:api/v2/aircraft/[A-F0-9]{6}|static/aircraft-images/[A-Za-z0-9_-]{1,48}-thumb\.jpg)|'
    r't\.plnspttrs\.net/[0-9]{5}/[0-9]{1,12}_[a-f0-9]{10}_t\.jpg|'
    r'nominatim\.openstreetmap\.org/search\?format=jsonv2&addressdetails=1&namedetails=1&accept-language=en&limit=6&q=(?:[A-Za-z0-9]|%20){2,120}|'
    r'tile\.openstreetmap\.org/(?:[0-9]|1[0-4])/\d{1,5}/\d{1,5}\.png|'
    r'api\.rainviewer\.com/public/weather-maps\.json|'
    r'tilecache\.rainviewer\.com/v2/radar/[A-Za-z0-9_-]+/256/7/\d{1,3}/\d{1,3}/2/1_1\.png|'
    r'api\.adsb\.lol/v2/lat/-?\d{1,2}\.\d{5}/lon/-?\d{1,3}\.\d{5}/dist/\d{1,3}|'
    r'aviationweather\.gov/api/data/stationinfo\?bbox=-?\d{1,2}\.\d{4},-?\d{1,3}\.\d{4},-?\d{1,2}\.\d{4},-?\d{1,3}\.\d{4}&format=json|'
    r'aviationweather\.gov/api/data/(?:metar|taf|airport)\?ids=[A-Z]{4}&format=json)')
cache={}
lock=Lock()
# Serialize each origin separately so weather cannot block maps or aircraft.
origins={}
last_search=0.
sessions={}
cooldowns={}
OSM=ROOT/'.tools/osm'
def purge():
    with lock:
        cache.clear()
        for path in OSM.glob('*.png'):
            if re.fullmatch(r'\d+-\d+-\d+\.png',path.name):path.unlink(missing_ok=True)

search_host=os.getenv('GIGI_OSM_HOST','nominatim.openstreetmap.org')
if not re.fullmatch('[a-z0-9.-]+',search_host):raise ValueError('Invalid geocoder host')
def feed(url,key="",form="",meta=None):
    global last_search
    if not FEEDS.fullmatch(url):return 400,b''
    if meta is None:meta={}
    host=urlsplit(url).hostname
    if not isinstance(key,str) or not isinstance(form,str) or len(key)>8192 or len(form)>1024:return 400,b''
    if any(ord(x)<32 or ord(x)>126 for x in key+form):return 400,b''
    params={}
    headers={'User-Agent':'GigiRadar/1.0 (ESP32-S3 browser simulator)'}
    if host=='auth.opensky-network.org':
        if key or not re.fullmatch(r'grant_type=client_credentials&client_id=[a-zA-Z0-9%._~-]+&client_secret=[a-zA-Z0-9%._~-]+',form):return 400,b''
        headers['Content-Type']='application/x-www-form-urlencoded'
    elif form:return 400,b''
    elif key:
        if host=='opensky-network.org' and key.startswith('Bearer '):headers['Authorization']=key
        elif host=='api.adsb.lol':headers['x-api-key']=key
        elif host=='maps.geoapify.com':params['apiKey']=key
        elif host=='tiles.stadiamaps.com':params['api_key']=key
        elif host=='api.thunderforest.com':params['apikey']=key
        else:return 400,b''
    osm=url.startswith('https://tile.openstreetmap.org/')
    if osm:
        path=OSM/url.split('org/')[-1].replace('/','-')
        if path.is_file() and time.time()-path.stat().st_mtime<604800:
            return 200,path.read_bytes()
    with lock:
        origin=origins.setdefault(urlsplit(url).hostname,Lock())
    with origin:
        with lock:
            stamp,data=cache.get(url,(0,None))
            if time.monotonic()<stamp:return data
        geocode=url.startswith('https://nominatim.openstreetmap.org/')
        upstream=url
        if geocode:
            time.sleep(max(0,last_search+1.2-time.monotonic()))
            last_search=time.monotonic()
            upstream=url.replace('nominatim.openstreetmap.org',search_host,1)
        if host=='opendata.adsb.fi':
            time.sleep(max(0,cooldowns.get(host,0)-time.monotonic()))
            cooldowns[host]=time.monotonic()+1.01
        if host not in sessions:sessions[host]=requests.Session()
        session=sessions[host]
        session.cookies.clear()
        try:
            with session.request('POST' if form else 'GET',upstream,timeout=14 if 'aviationweather.gov/' in url else 8,
                    allow_redirects=False,stream=True,headers=headers,params=params,data=form or None) as r:
                body=r.raw.read(1048577,decode_content=True)
                if len(body)>1048576:return 502,b''
                data=(r.status_code,body)
                pause=r.headers.get('Retry-After') or r.headers.get('X-Rate-Limit-Retry-After-Seconds')
                if pause and re.fullmatch(r'[A-Za-z0-9 ,:-]{1,60}',pause):meta['Retry-After']=pause
                control=r.headers.get('Cache-Control','').lower()
                age=re.search(r'max-age=(\d+)',control)
                if 'no-store' in control or 'no-cache' in control:meta['X-Cache-TTL']='0'
                elif age:meta['X-Cache-TTL']=str(min(int(age.group(1)),604800))
        except Exception:return 502,b''
        if data[0]==204 and 'aviationweather.gov/' in url:data=(200,b'[]')
        if data[0]==200 and meta.get('X-Cache-TTL')!='0':
            if osm:
                with lock:
                    path.parent.mkdir(exist_ok=True,parents=True)
                    with NamedTemporaryFile(dir=path.parent,delete=False) as tmp:tmp.write(data[1])
                    Path(tmp.name).replace(path)
            if geocode:
                with lock:
                    cache[url]=(time.monotonic()+86400,data)
                    if len(cache)>90:cache.pop(next(iter(cache)))
        return data

class Handler(BaseHTTPRequestHandler):
    def log_request(self,code='-',size='-'):
        if code!=200:self.log_message('Request failed %s',code)
    def do_POST(self):
        if self.headers.get('Sec-Fetch-Site')!='same-origin' or self.headers.get('Origin') not in ('http://127.0.0.1:8765','http://localhost:8765'):
            return self.send_error(403)
        if self.path=='/purge':
            purge()
            self.send_response(204)
            self.end_headers()
            return
        if not self.path.startswith('/feed?'):return self.send_error(404)
        self.do_GET()
    def do_GET(self):
        meta={}
        if self.headers.get('Host') not in ('127.0.0.1:8765','localhost:8765'):return self.send_error(400)
        target=urlsplit(self.path)
        if target.path in ASSETS:
            name,mime=ASSETS[target.path]
            body=(ROOT/name).read_bytes()
            status=200
        elif target.path=='/local-airports' and self.headers.get('Sec-Fetch-Site')=='same-origin':
            local=ROOT/'.tools/simulator-airports.json'
            body=local.read_bytes() if local.is_file() and local.stat().st_size<4096 else b'[]'
            mime='application/json'
            status=200
        elif target.path=='/feed':
            credentials={}
            if self.command=='POST':
                try:
                    length=int(self.headers.get('Content-Length',0))
                    if not 0<length<10240:return self.send_error(400)
                    credentials=json.loads(self.rfile.read(length))
                    if not isinstance(credentials,dict) or set(credentials)!={'key','form'}:return self.send_error(400)
                except (ValueError,TypeError):return self.send_error(400)
            status,body=feed(parse_qs(target.query).get('url',[''])[0],meta=meta,**credentials)
            mime='application/octet-stream'
        else:return self.send_error(404)
        self.send_response(status)
        for k,v in meta.items():self.send_header(k,v)
        self.send_header('Cross-Origin-Opener-Policy','same-origin')
        self.send_header('Cross-Origin-Embedder-Policy','require-corp')
        self.send_header('Cross-Origin-Resource-Policy','same-origin')
        self.send_header('Content-Type',mime)
        self.send_header('Content-Length',str(len(body)))
        self.send_header('Cache-Control','no-store')
        self.end_headers()
        self.wfile.write(body)
if __name__=='__main__':
    print('GigiRadar firmware at http://127.0.0.1:8765/',flush=True)
    ThreadingHTTPServer(('127.0.0.1',8765),Handler).serve_forever()
