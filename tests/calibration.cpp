#include "../src/calibration.h"
#include <cassert>
#include <limits>
using namespace touchmap;

int main(){
    Transform t;
    assert(t.fit(corners));
    for(auto p:corners)assert(error(p,t.apply(p))==0);
    for(bool rotated:{false,true}){
        Point sample[4];
        for(int i=0;i<4;i++){
            Point p=orient(corners[i],rotated);
            sample[(i+(rotated?2:0))%4]={int(round(p.x*.94+p.y*.02+6)),int(round(p.y*.96-p.x*.01+4))};
        }
        assert(t.fit(sample));
        for(int i=0;i<4;i++){
            Point hit=orient(t.apply(sample[(i+(rotated?2:0))%4]),rotated);
            assert(error(hit,corners[i])<=2);
        }
        assert(error(t.apply({122,156}),center)<=4);
        for(Point p:{Point{0,0},Point{239,319}}){
            auto hit=t.apply(p);
            assert(hit.x>=0&&hit.x<240&&hit.y>=0&&hit.y<320);
        }
    }
    Point bad[4]={{26,30},{213,30},{185,270},{26,289}};
    assert(!t.fit(bad));
    bad[0]={220,310};
    assert(!t.fit(bad));
    Transform invalid;
    invalid.xx=std::numeric_limits<float>::quiet_NaN();
    assert(!invalid.valid());
    Sample sample;
    sample.add({100,101});sample.add({102,103});
    assert(sample.mean().x==101&&sample.mean().y==102&&!sample.invalid);
    sample.add({165,130});assert(sample.invalid);
}
