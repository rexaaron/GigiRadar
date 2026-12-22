"""Offline regression checks for projection, aircraft icons and compositing."""
import json
from uuid import uuid4
import reports
import unittest
from unittest.mock import patch
from PIL import Image
import layers
import server
import web

class MapTests(unittest.TestCase):
    def test_browser_transport(self):
        for url in ('https://hexdb.io/api/v2/aircraft/4010EE',
                    'https://hexdb.io/static/aircraft-images/G-EZBZ-thumb.jpg',
                    'https://t.plnspttrs.net/12345/1234567_0123456789_t.jpg',
                    'https://vrs-standing-data.adsb.lol/routes/EI/EIN17A.json',
                    'https://api.adsbdb.com/v0/callsign/EIN17A',
                    'https://hexdb.io/api/v2/routes/EIN17A',
                    'https://tile.openstreetmap.org/14/8191/8191.png',
                    'https://api.adsb.lol/v2/lat/-33.86880/lon/151.20930/dist/1',
                    'https://aviationweather.gov/api/data/stationinfo?bbox=40.0000,-74.0000,41.0000,-73.0000&format=json',
                    'https://aviationweather.gov/api/data/metar?ids=EHAM&format=json'):
            self.assertTrue(web.FEEDS.fullmatch(url))
        self.assertEqual(web.feed("https://example.com/")[0],400)
        for url in ("https://hexdb.io/api/v2/aircraft/ABCDEF/other",
                    "https://hexdb.io/static/aircraft-images/../invalid-thumb.jpg",
                    "https://vrs-standing-data.adsb.lol/routes/EI/EIN17A.json?q=1"):
            self.assertEqual(web.feed(url)[0],400)
        self.assertEqual(web.feed("https://tile.openstreetmap.org/../private")[0],400)

    def test_submitted_search_cache(self):
        url=('https://nominatim.openstreetmap.org/search?format=jsonv2&addressdetails=1'
             '&namedetails=1&accept-language=en&limit=6&q=AMS%20airport')
        with patch.object(web,'cache',{}), patch.object(web,'last_search',0), \
             patch.object(web.requests.Session,'request') as get, patch.object(web.time,'sleep') as sleep:
            response=get.return_value.__enter__.return_value
            response.status_code=200
            response.headers={}
            response.raw.read.return_value=b'[]'
            self.assertEqual(web.feed(url),(200,b'[]'))
            self.assertEqual(web.feed(url),(200,b'[]'))
            self.assertEqual(get.call_count,1)
            web.feed(url.replace('AMS','LHR'))
            self.assertGreaterEqual(sleep.call_args[0][0],1.0)

    def test_provider_proxy(self):
        token=str(uuid4())
        maps={'maps.geoapify.com/v1/tile/osm-bright':'apiKey',
              'tiles.stadiamaps.com/tiles/alidade_smooth':'api_key',
              'api.thunderforest.com/outdoors':'apikey'}
        with patch.object(web.requests.Session,'request') as send:
            response=send.return_value.__enter__.return_value
            response.headers={'Retry-After':'60','Cache-Control':'private, no-store'}
            response.status_code=429
            response.raw.read.return_value=b''
            for base,key in maps.items():
                url='https://'+base+'/8/128/90.png'
                meta={}
                self.assertEqual(web.feed(url,token,meta=meta)[0],429)
                self.assertEqual(meta,{'Retry-After':'60','X-Cache-TTL':'0'})
                opts=send.call_args.kwargs
                self.assertEqual(opts['params'],{key:token})
                self.assertFalse(opts['allow_redirects'])
                self.assertNotIn(token,send.call_args.args[1])
            sky='https://opensky-network.org/api/states/all?lamin=20.00000&lomin=-65.00000&lamax=22.00000&lomax=-61.00000'
            self.assertEqual(web.feed(sky,'Bearer '+token)[0],429)
            self.assertIn('Authorization',send.call_args.kwargs['headers'])
            self.assertEqual(web.feed('https://api.adsb.lol/v2/lat/52.31000/lon/4.78000/dist/10',token)[0],429)
            self.assertIn('x-api-key',send.call_args.kwargs['headers'])
            url='https://auth.opensky-network.org/auth/realms/opensky-network/protocol/openid-connect/token'
            form='grant_type=client_credentials&client_id='+token+'&client_secret='+token
            self.assertEqual(web.feed(url,form=form)[0],429)
            self.assertEqual(send.call_args.args[0],'POST')
            self.assertEqual(send.call_args.kwargs['data'],form)
            send.reset_mock()
            self.assertEqual(web.feed(sky,form=form)[0],400)
            self.assertEqual(web.feed('https://hexdb.io/api/v2/routes/EIN17A',token)[0],400)
            self.assertEqual(web.feed(sky,'Bearer '+token+'\n')[0],400)
            self.assertEqual(web.feed(url+'?extra=1',form=form)[0],400)
            send.assert_not_called()

    def test_alignment(self):
        for center in server.CENTERS.values():
            for z in range(8,12):
                traffic={'aircraft':[dict(lat=center[0],lon=center[1],t='C172')]}
                plane=server.visible(traffic,center,z)[0]
                self.assertEqual(plane[5:8],[120,132,1])
                x,y=layers.project(*center,z)
                low=layers.project(*center,7)
                for a,b in zip((x,y),low):
                    self.assertAlmostEqual(a,b*2**(z-7))

    def test_icons(self):
        for t in ['A320','A20N','B738','B77W','B38M','E190','A359','E75L']:
            self.assertEqual(server.kind(t,None),0,t)
        for t in ['C172','PA28','SR22','DA40','BE36','PC12']:
            self.assertEqual(server.kind(t,None),1,t)
        self.assertEqual(server.kind('R44',None),2)
        self.assertEqual(server.kind('ZZZZ',None),3)

    def test_draw_order(self):
        center=server.CENTERS['AMS']
        for t in ['A320','C172']:
            flight=dict(lat=center[0],lon=center[1],t=t,hex='123456')
            with patch.object(server,'fetch',return_value=dict(aircraft=[flight],stamp=0,error=False)), \
                 patch.object(layers,'background',return_value=Image.new('RGB',layers.MAP_SIZE,'black')), \
                 patch.object(layers,'latest',return_value=(0,'test')), \
                 patch.object(layers,'tiles',return_value=Image.new('RGBA',layers.MAP_SIZE,'red')):
                def frame(wx):
                    data=server.make_frame('AMS',8,wx,{})
                    return data[4+int.from_bytes(data[:4],'little'):]
                dry,wet=frame(False),frame(True)
                self.assertEqual(len(wet),153600)
                self.assertNotEqual(wet[32000:32002],dry[32000:32002])
                pos=(132*240+120)*2
                self.assertEqual(wet[pos:pos+2],dry[pos:pos+2])
                self.assertEqual(int.from_bytes(wet[pos:pos+2],'little'),0x3f6e)

    def test_portrait_palette(self):
        def chart(color):
            with patch.object(layers,'tiles',return_value=Image.new('RGBA',layers.MAP_SIZE,color)):
                layers.background.cache_clear()
                return layers.background((0,0),8).getpixel((0,0))
        try:
            self.assertEqual(layers.MAP_SIZE,(240,184))
            self.assertEqual(chart((170,211,223)),(5,5,5))
            self.assertEqual(chart((255,255,255)),(25,25,25))
            self.assertEqual(chart((0,0,0)),(106,106,106))
        finally:
            layers.background.cache_clear()

    def test_portrait_aircraft_and_tabs(self):
        center=server.CENTERS['AMS']
        aircraft=[dict(lat=center[0],lon=center[1]+offset,t=t,hex=str(i))
                  for i,(offset,t) in enumerate([(0,'C172'),(.3,'A320'),(-.3,'C172')])]
        with patch.object(server,'fetch',return_value=dict(aircraft=aircraft,stamp=0,error=False)), \
             patch.object(layers,'render',return_value=(bytes(240*184*3),dict(map=True,wx='off'))):
            data=server.make_frame('AMS',8,False,{})
            end=4+int.from_bytes(data[:4],'little')
            meta=json.loads(data[4:end])
            def rgb(x,y):
                pos=end+(y*240+x)*2
                return int.from_bytes(data[pos:pos+2],'little')
            for x,y,ident,kind in meta['planes']:
                self.assertEqual(rgb(x,y),{'0':0x3f6e,'1':0xfdca,'2':0x667f}[ident])
            self.assertEqual(len(meta['planes']),3)
            self.assertEqual(rgb(40,288),0x3f6e)
            self.assertNotEqual(rgb(120,288),0x3f6e)

    def test_preset_coordinates(self):
        args={'lat':['-33.8688'],'lon':['151.2093']}
        center=server.map_center('HOME',args)
        self.assertEqual(center,(-33.8688,151.2093))
        with self.assertRaises(ValueError):
            server.map_center('HOME',dict(args,lat=['nan']))
        data={'aircraft':[{'lat':0,'lon':-179.99,'t':'C172'}]}
        p=server.visible(data,(0,179.99),8)[0]
        self.assertLess(abs(p[5]-120),5)

    def test_report_status(self):
        self.assertEqual(reports.parse('metar','KJFK',[],0)[0],'NO REPORT')
        obs=dict(icaoId='KJFK',obsTime=1,rawOb='METAR KJFK 010000Z')
        self.assertTrue(reports.parse('metar','KJFK',[obs],6000)[0].startswith('OLD'))
        self.assertEqual(reports.parse('metar','EHAM',[obs],2)[0],'NO REPORT')
        taf=dict(icaoId='KJFK',issueTime='2026-01-01T00:00:00Z',validTimeTo=10,rawTAF='TAF KJFK')
        self.assertTrue(reports.parse('taf','KJFK',[taf],11)[0].startswith('EXPIRED'))
        with self.assertRaises(ValueError): reports.reports('BAD/')

    def test_conditions(self):
        row=dict(wdir='VRB',wspd=10,wgst=15,visib='2',temp=0,dewp=-1,
                 altim=1013.25,wxString='-RA',fltCat='IFR',
                 clouds=[dict(cover='FEW',base=400),dict(cover='OVC',base=1700),dict(cover='BKN',base=800)])
        self.assertEqual(reports.decode(row),['IFR','Light rain','VRB 10G15 kt','2 SM',
                         '0 °C','-1 °C','1013 hPa','800 ft'])
        self.assertEqual(reports.decode(row,'us')[4:7],['32 °F','30.2 °F','29.92 inHg'])
        self.assertEqual(reports.decode(row,'metric')[-1],'244 m')
        self.assertEqual(reports.decode({})[2:],['--']*6)
        self.assertEqual(reports.decode(dict(wspd=0,rawOb='CAVOK'),'metric')[2:4],['Calm','10+ km'])

    def test_report_pages(self):
        pair=[('OBS','METAR KJFK 010000Z'),('ISSUED','TAF KJFK '+' '.join(
            'FM01%02d00 08008KT P6SM SCT250'%i for i in range(12)))]
        def page(i):
            data=server.weather_screen('KJFK',i)
            end=4+int.from_bytes(data[:4],'little')
            self.assertEqual(len(data)-end,153600)
            return json.loads(data[4:end]),data[end:]
        with patch.object(reports,'reports',return_value=pair):
            meta,first=page(0)
            last,final=page(99)
            self.assertEqual(meta['pages'],7)
            self.assertEqual(last['page'],6)
            self.assertNotEqual(first,final)

if __name__=='__main__': unittest.main()
