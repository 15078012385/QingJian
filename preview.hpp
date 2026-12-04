#pragma once
#include "media.hpp"
#include <vlc/vlc.h>
#include <mutex>
// All transport commands come from the UI thread. VLC writes the back buffer
// on its decoder thread and publishes complete frames under a short lock.
class Preview {
    libvlc_instance_t* engine=nullptr;
    struct Channel{
        libvlc_media_player_t* player=nullptr;
        bool started=false,ready=false,wantPlay=false,seek=false;
        double target=0,rate=1;
    } picture,sound;
    int width=0,height=0;std::vector<unsigned char> back,front;
    std::mutex lock;
    static void* acquire(void* ctx,void** p){auto& self=*static_cast<Preview*>(ctx);*p=self.back.data();return nullptr;}
    static void publish(void* ctx,void*,void*const*){auto& self=*static_cast<Preview*>(ctx);
        std::lock_guard guard(self.lock);self.front=self.back;self.changed=true;}
    static void present(void*,void*){}
    void release(Channel& c){if(c.player){libvlc_media_player_stop(c.player);libvlc_media_player_release(c.player);}c={};}
    void attach(Channel& c,const W& path,bool isVideo){
        release(c);if(path.empty())return;
        auto m=libvlc_media_new_path(engine,utf8(path).c_str());if(!m)throw std::runtime_error("Cannot open media");
        libvlc_media_add_option(m,isVideo?":no-audio":":no-video");
        libvlc_media_add_option(m,":no-sub-autodetect-file");
        c.player=libvlc_media_player_new_from_media(m);libvlc_media_release(m);
        if(!c.player)throw std::runtime_error("Cannot initialize decoder");
        if(isVideo){libvlc_video_set_callbacks(c.player,acquire,publish,present,this);
            libvlc_video_set_format(c.player,"RV32",width,height,width*4);}
    }
    static void drive(Channel& c,double at,double rate,bool playing,bool jump){
        if(!c.player)return;
        auto state=libvlc_media_player_get_state(c.player);
        if(!c.started || state==libvlc_Ended || state==libvlc_Stopped){
            if(state==libvlc_Ended)libvlc_media_player_stop(c.player);
            if(libvlc_media_player_play(c.player)<0)return;
            c.started=true;c.ready=false;c.seek=true;
        }
        if(rate!=c.rate){libvlc_media_player_set_rate(c.player,(float)rate);c.rate=rate;}
        c.target=at;c.wantPlay=playing;c.seek|=jump;
        service(c);
    }
    static void service(Channel& c){
        if(!c.started)return;
        auto st=libvlc_media_player_get_state(c.player);
        if(st!=libvlc_Playing && st!=libvlc_Paused)return;
        if(!c.ready){c.ready=true;c.seek=true;}
        if(c.seek){libvlc_media_player_set_time(c.player,(libvlc_time_t)std::llround(c.target*1000));c.seek=false;}
        if(c.wantPlay && st==libvlc_Paused)libvlc_media_player_set_pause(c.player,0);
        if(!c.wantPlay && st==libvlc_Playing)libvlc_media_player_set_pause(c.player,1);
    }
    static void idle(Channel& c){if(!c.started)return;c.wantPlay=false;service(c);}
public:
    std::atomic_bool changed=false;
    int vindex=-1,aindex=-1;
    Preview(){const char* opts[]={"--quiet","--ignore-config","--no-osd","--no-video-title-show","--no-snapshot-preview","--no-media-library"};
        engine=libvlc_new(6,opts);if(!engine)throw std::runtime_error("Cannot initialize bundled libVLC");}
    ~Preview(){release(picture);release(sound);if(engine)libvlc_release(engine);}
    void load(const Project& p){
        release(picture);release(sound);
        double factor=std::min({1.,1280./p.width,720./p.height});
        width=std::max(2,int(p.width*factor)/2*2);height=std::max(2,int(p.height*factor)/2*2);
        back.assign(width*height*4,0);front=back;vindex=aindex=-1;
        attach(picture,p.file,true);attach(sound,p.sound,false);
    }
    void replace(const W& path){attach(sound,path,false);aindex=-1;}
    void sync(const Project& p,bool playing,bool jump){
        int v=p.videoAt(p.time),a=p.audioAt(p.time);
        if(v>=0){auto c=p.v[v];drive(picture,c.in+(p.time-p.vstart(v))*c.rate,c.rate,playing,jump||v!=vindex);}
        else idle(picture);
        if(a>=0 && playing){auto c=p.a[a];drive(sound,c.in+p.time-c.start,1,true,jump||a!=aindex);}
        else idle(sound);
        vindex=v;aindex=a;
    }
    void service(){service(picture);service(sound);}
    void paint(HDC dc,RECT box,int layout,double zoom,double dx,double dy){
        if(vindex<0||!width)return;
        double r=std::min(double(box.right-box.left)/width,double(box.bottom-box.top)/height)*zoom;
        int w=int(width*r),h=int(height*r);int x=(box.left+box.right-w)/2+(int)dx,y=(box.top+box.bottom-h)/2+(int)dy;
        BITMAPINFO bi{};bi.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
        std::lock_guard guard(lock);
        int saved=SaveDC(dc);IntersectClipRect(dc,box.left,box.top,box.right,box.bottom);
        SetStretchBltMode(dc,COLORONCOLOR);
        auto tile=[&](int l,int t,int cw,int ch){StretchDIBits(dc,l,t,cw,ch,0,0,width,height,front.data(),&bi,DIB_RGB_COLORS,SRCCOPY);};
        if(layout==1)tile(x,y,w,h);
        else {for(int col=0;col<2;col++){if(layout==2)tile(x+col*w/2,y+h/4,w/2,h/2);
             else for(int row=0;row<2;row++)tile(x+col*w/2,y+row*h/2,w/2,h/2);}}
        RestoreDC(dc,saved);
    }
};
