#include "../firmware/esp/src/HostSerial.h"
#include <cassert>
#include <cstring>
int main() {
  BoardHost::begin();
#if BOARD_S3_HOST_TRANSPORT==2
  assert(!strcmp(BoardHost::transport(),"otg")&&BoardHost::native());
  assert((hostInitSteps==std::vector<int>{0,4,1,2,3,5}));
  assert(!BoardHost::port().reboot); // Before enumeration, not after a host DTR.
  assert(!BoardHost::connected());hostNativeConnected=true;assert(BoardHost::connected());
#elif BOARD_S3_HOST_TRANSPORT==1
  assert(!strcmp(BoardHost::transport(),"hwcdc")&&BoardHost::native());
  assert((hostInitSteps==std::vector<int>{1,2,3}));
  assert(!BoardHost::connected());hostNativeConnected=true;assert(BoardHost::connected());
#else
  assert(!strcmp(BoardHost::transport(),"uart0")&&!BoardHost::native());
  assert(&BoardHost::port()==&Serial0&&BoardHost::connected());
  assert((hostInitSteps==std::vector<int>{3}));
#endif
}
