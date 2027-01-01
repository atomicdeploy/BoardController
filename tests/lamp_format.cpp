#include <cassert>
#include "../firmware/lampcontroller/LampFormat.h"
using namespace LampFormat;
int main() {
    assert(root(nullptr,"curl/8")==Text);
    assert(root("*/*","curl/8")==Text);
    assert(root("TEXT/HTML","curl/8")==Html);
    assert(root("*/*","Mozilla/5.0")==Html);
    assert(root("text/html;q=0,*/*","Mozilla/5.0")!=Html);
    assert(root("application/json","Mozilla/5.0")==Json);
    assert(root("text/plain","Mozilla/5.0")==Text);
    assert(choose(nullptr,Text)==Text);
    assert(choose("*/*",Json)==Json);
    assert(choose("application/json",Text)==Json);
    assert(choose("TEXT/PLAIN",Json)==Text);
    assert(choose("application/json;q=0, */*;q=1",Json)==Text);
    assert(choose("text/plain;q=0.1,application/json;q=0.9",Text)==Json);
    assert(choose("application/json;charset=utf-8",Text)==Json);
    assert(choose("application/json;q=0.3,text/html;q=0.8",Text,true)==Html);
    assert(choose("text/html,*/*;q=0.8",Text,true)==Html);
    assert(choose("text/html",Text)==Unsupported);
    assert(choose("application/xml",Text,true)==Unsupported);
    assert(choose("text/*;q=0,application/*;q=1",Text)==Json);
    assert(choose("text/plain;q=0.9,application/json;q=0.9",Json)==Json);
    assert(choose("text/plain;q=2",Text)==Unsupported);
    assert(choose("text/plain;q=1.1",Text)==Unsupported);
    assert(choose("application/jsonp",Text)==Unsupported);
}
