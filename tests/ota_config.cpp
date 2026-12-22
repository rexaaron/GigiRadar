#include <initializer_list>
#include "../src/ota_config.h"
#include <cassert>
using namespace updates;

int main(){
    Config c{};
    assert(validSource(c));
    c.minutes=1;
    assert(!validSource(c));
    strcpy(c.source,"github");
    strcpy(c.address,"pilot/gigiradar");
    c.automatic=1;
    assert(validSource(c));
    c.minutes=0;
    assert(!validSource(c));
    c.minutes=10081;
    assert(!validSource(c));
    c.minutes=10080;
    for(const char *address : {"../repo","pilot/","pilot/repo/releases","/repo","bad name/repo"}){
        strcpy(c.address,address);
        assert(!validSource(c));
    }
    strcpy(c.source,"url");
    for(const char *address : {"https://updates.example.org/latest.ota","http://192.168.1.2:8000/r.ota","http://10.1.2.3/x","http://172.31.0.4/y"}){
        strcpy(c.address,address);
        assert(validSource(c));
    }
    for(const char *address : {"","https://","https://a/","https://a b/c","https://a:b@host/file","http://public.org/r.ota",
        "http://172.32.0.1/x","http://10.256.0.1/x","http://10.00.0.1/x","http://10.0.1/x","http://192.168.0.1:65600/x",
        "http://10.1.1.2.example.org/x","ftp://10.1.1.2/x"}){
        strcpy(c.address,address);
        assert(!validSource(c));
    }
}
