#include "../src/refresh.h"
#include <cassert>
int main(){
    radar::Refresh s;
    assert(s.due(123,0,true,false));
    assert(!s.due(123,0,false,false));
    s.interact(100);
    assert(!s.due(5099,100,true,true));
    assert(s.due(5100,100,true,true));
    assert(!s.due(71000,60000,true,true));
    assert(s.due(75000,60000,true,true));
    s.backoff(300000,300);
    assert(!s.due(302000,0,true,false));
    assert(s.due(600000,599999,true,true));
    s.backoff(UINT32_MAX-2000,5);
    assert(s.limited(2000)&&!s.limited(3000));
}
