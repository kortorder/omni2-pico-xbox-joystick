#include "omni_phone_wifi.hpp"
#include "omni_phone_relay.hpp"
#include "relay_protocol/relay_discovery.hpp"
#include "pico/cyw43_arch.h"
#include <vector>
#include <cstring>
#include <cstdio>
#include <cstdlib>
namespace {
std::uint64_t now=1;
int link=0,joins=0;
int pm_calls=0;
bool sta_enabled=false,pm_fail=false;
udp_recv_fn callback=nullptr;
unsigned checks=0;
unsigned sockets=0;
struct Out {scx2::Packet packet; ip_addr_t address; u16_t port;};
std::vector<Out> sent;
using Discovery = scx2::discovery::Wire;
struct DiscoveryOut { Discovery bytes; ip_addr_t address; u16_t port; };
std::vector<DiscoveryOut> responses;
const auto request=scx2::discovery::request({2,3,4,5,6,7},{8,9,10,11}).value();
void check(bool ok,const char*name) {++checks;if(!ok){std::fprintf(stderr,"FAIL %s\n",name);std::exit(1);}}
void deliver(const std::uint8_t *data,std::uint16_t size,ip_addr_t address,u16_t port) {
    auto *p=new pbuf; p->tot_len=size;p->source=address;std::memcpy(p->data,data,size);
    // Address deliberately lives in the same allocation as pbuf. ASan detects use after free.
    callback(nullptr,nullptr,p,&p->source,port);
}
void inject(const scx2::Packet &packet,ip_addr_t address,u16_t port) {
    auto wire=scx2::encode(packet);check(wire.has_value(),"valid fixture packet");
    deliver(wire->bytes.data(),wire->size,address,port);
}
void probe(ip_addr_t address, u16_t port, bool expect, const Discovery &wire=request) {
    auto *r=omni::phone_relay();
    const auto active=r->active(), armed=r->armed(), ready=r->ready();
    const auto before=sent.size(), count=responses.size();
    const auto ticket=r->pending_ticket();
    const auto axes=r->source();
    deliver(wire.data(),wire.size(),address,port);
    check(before==sent.size() && active==r->active() && armed==r->armed() && ready==r->ready() &&
          ticket==r->pending_ticket() && axes==r->source(), "discovery does not touch SCX2 or USB");
    check(responses.size()==count+unsigned(expect),"expected discovery response count");
    if (expect) {
        auto echo=wire;
        echo[5]=2;
        const auto &out=responses.back();
        check(echo==out.bytes && ip_addr_cmp(&out.address,&address) && out.port==port,
              "same challenge and station MAC returned to copied source endpoint");
    }
}
void complete() {
    auto *r=omni::phone_relay();r->poll(true,++now);r->prepare(now);
    auto ticket=r->pending_ticket();check(ticket!=0,"source USB work exists");r->submitted(ticket);r->complete(ticket,true,++now);
}
}
WifiState cyw43_state;
std::uint64_t time_us_64(){return now;}
std::uint64_t get_rand_64(){return 123456;}
int cyw43_arch_init_with_country(int){return 0;}
void cyw43_arch_lwip_begin(){}
void cyw43_arch_lwip_end(){}
void cyw43_arch_enable_sta_mode(){sta_enabled=true;}
int cyw43_wifi_pm(WifiState*,std::uint32_t mode){
    ++pm_calls;check(sta_enabled&&joins==0&&mode==CYW43_NONE_PM,"disable PM only after STA-up and before joining");
    return pm_fail?-1:0;
}
int cyw43_arch_wifi_connect_async(const char*,const char*,int){check(pm_calls==1&&!pm_fail,"join requires successful PM setup");++joins;return 0;}
int cyw43_tcpip_link_status(WifiState*,int){return link;}
udp_pcb *udp_new_ip_type(int){++sockets;return new udp_pcb;}
int udp_bind(udp_pcb*,const ip_addr_t*,u16_t port){check(port==42737,"dedicated relay port");return ERR_OK;}
void udp_recv(udp_pcb*,udp_recv_fn cb,void*){callback=cb;}
void udp_remove(udp_pcb*p){delete p;callback=nullptr;}
pbuf *pbuf_alloc(int,std::uint16_t length,int){auto*p=new pbuf;p->tot_len=length;return p;}
int pbuf_take(pbuf*p,const void*data,std::uint16_t n){std::memcpy(p->data,data,n);return ERR_OK;}
std::uint16_t pbuf_copy_partial(pbuf*p,void*data,std::uint16_t n,std::uint16_t at){std::memcpy(data,p->data+at,n);return n;}
void pbuf_free(pbuf*p){delete p;}
int udp_sendto(udp_pcb*,pbuf*p,const ip_addr_t*a,u16_t port){
    if (p->tot_len==request.size()) {
        Discovery bytes{};
        std::memcpy(bytes.data(),p->data,p->tot_len);
        responses.push_back({bytes,*a,port});
        return ERR_OK;
    }
    auto packet=scx2::decode(p->data,p->tot_len);check(packet.has_value(),"valid wire reply");sent.push_back({*packet,*a,port});return ERR_OK;
}
int main(int argc,char**){
    pm_fail=argc>1;
    check(omni::phone_wifi_radio_init()==0,"country-aware radio init");omni::phone_wifi_start();
    if(pm_fail){
        link=3;cyw43_state.netif[0].address={{192,0,2,9}};
        for(unsigned i=0;i<5;++i){now+=15000000;omni::phone_wifi_poll(now);omni::phone_relay()->poll(true,now);}
        const auto s=omni::phone_wifi_status();
        check(pm_calls==1&&joins==0&&!callback,"PM failure never joins or opens relay listener");
        check(s[2]==5&&s[4]==0&&s[7]==0&&s[10]==0&&s[11]==0,"PM failure never advertises IP or readiness");
        check(!omni::phone_relay()->active()&&!omni::phone_relay()->ready(),"PM failure keeps source retired");
        std::printf("PASS: %u low-latency configuration failure checks\n",checks);return 0;
    }
    check(joins==1,"asynchronous join begins once");omni::phone_wifi_poll(++now);
    check(omni::phone_wifi_status()[2]==4,"down reported accurately");
    const ip_addr_t a{{192,0,2,1}},b{{192,0,2,2}};
    link=3;cyw43_state.netif[0].address={{192,0,2,9}};omni::phone_wifi_poll(++now);
    // Discovery is independent of USB readiness, even before the neutral barrier.
    probe(b,6000,OMNI_CHAIR_DISCOVERY);
    complete();
    auto status=omni::phone_wifi_status();check(status[1]==1&&status[2]==3&&status[4]==192&&status[7]==9,"read-only live IP status");
#if OMNI_CHAIR_DISCOVERY
    auto &station=cyw43_state.netif[0];
    probe(a,5000,true);
    probe(a,0,false);
    probe({{192,0,3,1}},5000,false); // off-subnet
    probe({{192,0,2,0}},5000,false); // network
    probe({{192,0,2,255}},5000,false); // broadcast
    probe(station.address,5000,false);
    station.hwaddr_len=0;probe(a,5000,false);station.hwaddr_len=6;
    station.hwaddr[5]=3;probe(a,5000,false);station.hwaddr[5]=7;
    for (auto index : {0,1,2,3,4,5,6,7,24,25,26,27,28,29,30,31}) {
        auto bad=request;bad[index]^=7;probe(a,5000,false,bad);
    }
    auto bad=request;bad[5]=2;probe(a,5000,false,bad);
    std::fill_n(bad.begin()+8,16,0);bad[5]=1;probe(a,5000,false,bad);
    std::array<std::uint8_t,80> padded{};
    std::copy(request.begin(),request.end(),padded.begin());
    const auto replies=responses.size();
    for (unsigned size=0;size<=80;++size)
        if (size!=request.size()) deliver(padded.data(),size,a,5000);
    check(sent.empty() && responses.size()==replies && !omni::phone_relay()->active(),"invalid lengths silent");
#endif
    scx2::Packet hello;hello.session[0]=1;inject(hello,a,5000);
    check(sent.back().packet.hid_ready&&ip_addr_cmp(&sent.back().address,&a),"HELLO reply uses copied source address");
    auto state=sent.back().packet;state.kind=scx2::Kind::state;state.hid_ready=false;state.sequence=1;
    inject(state,a,5000);
    probe(b,6000,OMNI_CHAIR_DISCOVERY);
    complete();check(sent.back().packet.kind==scx2::Kind::ack && ip_addr_cmp(&sent.back().address,&a) &&
                     sent.back().port==5000,"actual completion ACK goes to pinned sender");
    auto stop=state;stop.kind=scx2::Kind::stop;stop.sequence=2;inject(stop,a,5000);
    hello.session[0]=2;inject(hello,b,6000);check(!sent.back().packet.hid_ready&&ip_addr_cmp(&sent.back().address,&b),"unavailable offer replies to other endpoint");
    probe(b,6000,OMNI_CHAIR_DISCOVERY);
    complete();check(sent.back().packet.kind==scx2::Kind::stopped&&ip_addr_cmp(&sent.back().address,&a)&&sent.back().port==5000,"unavailable HELLO cannot steal delayed STOPPED");
#if OMNI_CHAIR_DISCOVERY
    auto *relay=omni::phone_relay();
    auto arm=[&](ip_addr_t sender,u16_t sourcePort) {
        ++hello.session[0];
        inject(hello,sender,sourcePort);
        state=sent.back().packet;
        check(state.hid_ready && state.session==hello.session, "fresh handshake at expected address");
        state.kind=scx2::Kind::state;state.hid_ready=false;state.sequence=1;
        inject(state,sender,sourcePort);complete();
        check(relay->armed() && relay->source()==omni::Axes{}, "neutral arming");
        state.sequence=2;state.state.axes[2]=1000;inject(state,sender,sourcePort);complete();
        check(relay->source()==omni::Axes{1000,0},"motion accepted");
    };
    arm(a,5000);
    now+=omni::PhoneRelay::lease_us-10;
    probe(b,6000,true);
    const auto old=sent.size();
    inject(hello,b,6000);
    check(sent.size()==old,"discovery cannot move active session to another endpoint");
    now+=10;relay->poll(true,now);
    check(!relay->active() && relay->source()==omni::Axes{}, "discovery cannot renew lease");
    complete();
    arm(b,6000); // new phone address following expiry
    station.address={{192,0,2,22}};probe(b,6000,false);
    omni::phone_wifi_poll(++now);
    check(!relay->active() && !relay->armed() && relay->source()==omni::Axes{},
          "local address change without link loss retires old camera control");
    probe(b,6000,true);
    complete();
    state.sequence=3;inject(state,b,6000);
    check(!relay->active() && relay->source()==omni::Axes{}, "old stick cannot resume after local address change");
    arm(b,6000);
    station.mask={{255,255,252,0}};
    omni::phone_wifi_poll(++now);
    check(!relay->active() && relay->source()==omni::Axes{}, "mask change retires old stick");
    probe({{192,0,3,1}},6000,true); // Valid same /22
    probe({{192,0,4,1}},6000,false);
    complete();
    check(sockets==1,"one listener reused for all discovery, control and DHCP changes");
#endif
    link=0;omni::phone_wifi_poll(++now);status=omni::phone_wifi_status();
    check(status[2]==4&&status[4]==0&&status[7]==0&&!omni::phone_relay()->active(),"link loss clears diagnostics and phone source");
    check(joins==1,"loss does not spin asynchronous reconnect");now+=15000000;omni::phone_wifi_poll(now);check(joins==2,"bounded asynchronous Wi-Fi-only retry");
    std::printf("PASS: %u production Wi-Fi adapter checks (including pbuf address lifetime)\n",checks);
}
