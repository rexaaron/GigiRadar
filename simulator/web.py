"""Loopback transport for the browser firmware. All application logic lives in C++."""
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit,parse_qs
import os,re,time,requests
from threading import Lock

ROOT=Path(__file__).resolve().parents[1]
ASSETS={'/':('simulator/index.html','text/html; charset=utf-8'),'/Inter.ttf':('fonts/Inter.ttf','font/ttf'),
        '/firmware.js':('.tools/web/firmware.js','text/javascript'),'/firmware.wasm':('.tools/web/firmware.wasm','application/wasm')}
FEEDS=re.compile(r'https://(?:'
    r'nominatim\.openstreetmap\.org/search\?format=jsonv2&addressdetails=1&namedetails=1&accept-language=en&limit=6&q=(?:[A-Za-z0-9]|%20){2,120}|'
    r'tile\.openstreetmap\.org/(?:[7-9]|1[0-4])/\d{1,5}/\d{1,5}\.png|'
    r'api\.rainviewer\.com/public/weather-maps\.json|'
    r'tilecache\.rainviewer\.com/v2/radar/[A-Za-z0-9_-]+/256/7/\d{1,3}/\d{1,3}/2/1_1\.png|'
    r'api\.adsb\.lol/v2/lat/-?\d{1,2}\.\d{5}/lon/-?\d{1,3}\.\d{5}/dist/\d{1,3}|'
    r'aviationweather\.gov/api/data/(?:metar|taf)\?ids=[A-Z]{4}&format=json)')
cache={}
lock=Lock()
# Serialize each origin separately so weather cannot block maps or aircraft.
origins={}
last_search=0.
search_host=os.getenv('GIGI_OSM_HOST','nominatim.openstreetmap.org')
if not re.fullmatch('[a-z0-9.-]+',search_host):raise ValueError('Invalid geocoder host')
def feed(url):
    global last_search
    if not FEEDS.fullmatch(url):return 400,b''
    osm=url.startswith('https://tile.openstreetmap.org/')
    if osm:
        path=ROOT/'.tools/osm'/url.split('org/')[-1].replace('/','-')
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
        try:
            with requests.get(upstream,timeout=8,allow_redirects=False,stream=True,
                    headers={'User-Agent':'GigiRadar/1.0 (ESP32-S3 browser simulator)'}) as r:
                body=r.raw.read(1048577,decode_content=True)
                if len(body)>1048576:return 502,b''
                data=(r.status_code,body)
        except Exception:return 502,b''
        if data[0]==204 and 'aviationweather.gov/' in url:
            data=(200,b'[]')
        if data[0]==200:
            if osm:
                path.parent.mkdir(exist_ok=True,parents=True)
                path.write_bytes(data[1])
            ttl=15 if 'api.adsb.lol/' in url else 180
            with lock:
                cache[url]=(time.monotonic()+(86400 if geocode else ttl),data)
                if len(cache)>90:cache.pop(next(iter(cache)))
        return data

class Handler(BaseHTTPRequestHandler):
    def log_request(self,code='-',size='-'):
        if code!=200:self.log_message('Request failed %s',code)
    def do_GET(self):
        if self.headers.get('Host') not in ('127.0.0.1:8765','localhost:8765'):return self.send_error(400)
        target=urlsplit(self.path)
        if target.path in ASSETS:
            name,mime=ASSETS[target.path]
            body=(ROOT/name).read_bytes()
            status=200
        elif target.path=='/feed':
            status,body=feed(parse_qs(target.query).get('url',[''])[0])
            mime='application/octet-stream'
        else:return self.send_error(404)
        self.send_response(status)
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
