"""Web Mercator map and precipitation layers for the landscape display."""
import io
from pathlib import Path
import math
import re
import time
from concurrent.futures import ThreadPoolExecutor
from functools import lru_cache
import requests
from PIL import Image

POOL = ThreadPoolExecutor(max_workers=5)
MAP_SIZE = (240, 184)
TOP = 40


def project(lat, lon, zoom):
    world = 256 * 2**zoom
    return ((lon+180)/360*world,
            (1-math.asinh(math.tan(math.radians(lat)))/math.pi)/2*world)


def origin(center, zoom):
    x,y = project(*center, zoom)
    return round(x)-120, round(y)-MAP_SIZE[1]//2


@lru_cache(maxsize=128)
def tile(url):
    osm = url.startswith('https://tile.openstreetmap.org/')
    cache = Path(__file__).resolve().parents[1]/'.tools/osm'/url.split('org/')[-1].replace('/','-')
    if osm and cache.exists() and time.time()-cache.stat().st_mtime < 7*86400:
        payload = cache.read_bytes()
    else:
        r = requests.get(url, timeout=6, headers={'User-Agent':'GigiRadar/1.0 (local ESP32 display simulator)'})
        r.raise_for_status()
        payload = r.content
    image = Image.open(io.BytesIO(payload))
    if image.size != (256,256):
        raise ValueError("Invalid tile size")
    decoded = image.convert("RGBA")
    if osm and (not cache.exists() or time.time()-cache.stat().st_mtime >= 7*86400):
        cache.parent.mkdir(parents=True,exist_ok=True)
        cache.write_bytes(payload)
    return decoded


def tiles(center, zoom, path=None):
    z = min(7,zoom) if path else zoom
    scale = 2**(zoom-z)
    x,y = origin(center,zoom)
    x0,y0 = x//scale, y//scale
    x1,y1 = (x+239)//scale, (y+MAP_SIZE[1]-1)//scale
    urls = []
    for tx in range(x0//256,x1//256+1):
        for ty in range(y0//256,y1//256+1):
            if not 0<=ty<2**z: continue
            column=tx%(2**z)
            if path:
                url = f'https://tilecache.rainviewer.com{path}/256/{z}/{column}/{ty}/2/1_1.png'
            else:
                url = f'https://tile.openstreetmap.org/{z}/{column}/{ty}.png'
            urls.append((tx*256-x0,ty*256-y0,POOL.submit(tile,url)))
    out = Image.new("RGBA",(x1-x0+1,y1-y0+1))
    for dx,dy,future in urls:
        out.paste(future.result(),(dx,dy))
    if scale == 1:
        return out
    left,top = x/scale-x0,y/scale-y0
    return out.resize(MAP_SIZE,Image.Resampling.BILINEAR,
                      box=(left,top,left+240/scale,top+MAP_SIZE[1]/scale))


@lru_cache(maxsize=2)
def latest(bucket):
    r=requests.get('https://api.rainviewer.com/public/weather-maps.json',timeout=6)
    r.raise_for_status()
    f=r.json()['radar']['past'][-1]
    if not re.fullmatch(r'/v2/radar/[a-zA-Z0-9_-]+',f['path']):
        raise ValueError('Unexpected weather path')
    return int(f['time']), f['path']


@lru_cache(maxsize=18)
def background(center,zoom):
    base=tiles(center,zoom).convert('RGB')
    # Same dark chart as radar::chart on the ESP32.
    def chart(c):
        r,g,b=c
        shade=(255-((r+2*g+b)>>2))*59//255
        if b>r+22 and g>r+14 and b>=g: return (6,23,37)
        if g>r+10 and g>b+7:
            leaf=min(12,(g-r)//3)
            return (17+shade//2,53+shade//2+leaf,52+shade//2+leaf//2)
        return (22+shade,44+shade,56+shade)
    base.putdata([chart(c) for c in base.getdata()])
    return base


def render(center,zoom,weather):
    status={'map':True,'wx':'off','stamp':0}
    try:
        base=background(center,zoom).copy()
    except (requests.RequestException,OSError,ValueError):
        status['map']=False
        base=Image.new('RGB',MAP_SIZE,(15,30,44))
    if weather:
        try:
            stamp,path=latest(int(time.time()/180))
            rain=tiles(center,zoom,path)
            alpha=rain.getchannel('A')
            status.update(wx='rain' if alpha.getbbox() else 'clear',stamp=stamp)
            if time.time()-stamp>1800:
                status['wx']='stale'
            base.paste(rain,(0,0),alpha.point(lambda a: round(a*.76)))
        except (requests.RequestException,OSError,KeyError,IndexError,ValueError):
            status['wx']='unavailable'
    return base.tobytes(),status
