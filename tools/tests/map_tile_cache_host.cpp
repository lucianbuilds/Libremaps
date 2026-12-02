#include "MapTileCache.h"
#include <iostream>
#include <string>
int main(){int checks=0,failures=0;auto check=[&](bool pass){++checks;if(!pass){++failures;std::cerr<<"FAIL "<<checks<<"\n";}};
  fs::FS card;card.put("/a",std::string(40,'a'));card.put("/b",std::string(40,'b'));card.put("/c",std::string(40,'c'));
  MapTileCache cache(card);cache.configure(100);
  auto a=cache.acquire("/a"),b=cache.acquire("/b");check(a.data&&b.data&&cache.bytes()==80);
  auto c=cache.acquire("/c");check(!c.data&&a.data[0]=='a'&&b.data[0]=='b'); // both pinned
  cache.release(b.slot);c=cache.acquire("/c");check(c.data&&cache.contains("/a")&&!cache.contains("/b")&&cache.bytes()==80);
  cache.release(c.slot);card.failReadAfter=0;
  auto again=cache.acquire("/a");check(again.data==a.data&&cache.hits()==1);
  {CachedMapReader reader(cache,"/a");check(reader&&reader.read()=='a'&&reader.seek(39)&&reader.read()=='a'&&!reader.available());}
  const auto generation=cache.generation();cache.clear();check(cache.generation()!=generation&&!cache.contains("/a")&&a.data[0]=='a');
  cache.release(again.slot);cache.release(a.slot);check(!cache.bytes());
  check(!cache.acquire("/a").data&&cache.bytes()==0);
  card.failReadAfter=2;check(!cache.acquire("/b").data&&!cache.contains("/b"));
  card.failReadAfter=std::numeric_limits<size_t>::max();cache.configure(20);
  {CachedMapReader reader(cache,"/a");char out[40];check(reader.readBytes(out,40)==40&&out[39]=='a'&&!cache.bytes());}
  cache.configure(100);
  {CachedMapReader reader(cache,"/c");cache.clear();check(reader.read()=='c');}
  check(cache.bytes()==0);
  std::cout<<"PSRAM map cache: "<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
