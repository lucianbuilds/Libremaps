#include "GpsBaudScanner.h"
#include <cassert>
#include <cstdio>
static unsigned checks=0;
#define require(value) do {++checks;assert(value);} while(0)
int main(){
  GpsBaudScanner scanner;
  require(scanner.start(100,9600,true,1200)==9600&&!scanner.locked());
  require(scanner.poll(1299,false)==0&&scanner.baud()==9600);
  const uint32_t expected[]={4800,38400,57600,115200,19200,9600};
  uint32_t now=100;
  for(unsigned cycle=0;cycle<10;++cycle)for(uint32_t rate:expected){
    now+=1200;require(scanner.poll(now,false)==rate&&scanner.baud()==rate);
    require(scanner.poll(now,false)==0);
  }
  // Receiver comes online at 115200 long after the first complete pass. Lock
  // when a valid packet arrives, even at the exact next-switch boundary.
  for(unsigned i=0;i<4;++i){now+=1200;scanner.poll(now,false);}
  require(scanner.baud()==115200);
  now+=1200;require(scanner.poll(now,true)==0&&scanner.locked());
  require(scanner.poll(now+500000,false)==0&&scanner.baud()==115200);
  // A configured custom baud is also tried; no duplicate standard rate.
  require(scanner.start(0,19200,true,10)==19200&&!scanner.locked());
  const uint32_t custom[]={9600,4800,38400,57600,115200,19200};now=0;
  for(uint32_t rate:custom){now+=10;require(scanner.poll(now,false)==rate);}
  require(scanner.start(0,115200,true,10)==115200);
  const uint32_t configured[]={9600,4800,38400,57600,19200,115200};now=0;
  for(uint32_t rate:configured){now+=10;require(scanner.poll(now,false)==rate);}
  require(scanner.start(0,38400,false,1200)==38400);
  require(scanner.poll(999999,false)==0&&scanner.baud()==38400);
  require(scanner.poll(999999,true)==0&&scanner.locked());
  // Long foreground operations advance only one rate, giving it a full
  // receive window rather than skipping every candidate on return.
  scanner.start(0,9600,true,1200);
  require(scanner.poll(100000,false)==4800);
  require(scanner.poll(100001,false)==0);
  require(scanner.poll(101200,false)==38400);
  scanner.start(UINT32_MAX-599,9600,true,1200);
  require(scanner.poll(599,false)==0);
  require(scanner.poll(600,false)==4800);
  require(scanner.start(0,0,true,0)==9600);
  require(scanner.poll(0,false)==0&&scanner.poll(1,false)==4800);
  printf("GPS nonblocking baud scanner: %u checks passed\n",checks);
}
