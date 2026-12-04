#include "preview.hpp"
#include <windowsx.h>
#include <shellapi.h>
#include <commdlg.h>
#include <thread>
#include <chrono>
#include <memory>
#include <cwctype>
using Clock=std::chrono::steady_clock;
constexpr UINT Finished=WM_APP+1;
enum Action{Open=100,Export,Undo,Redo,Cut,Remove,Link,Fullscreen,Replace,Reset,Layout1,Layout2,Layout4,Rate1=120};
const double speeds[]={.5,1,1.25,1.5,2,3,4};
enum class Gesture{None,Seek,Pan,Divider,Scroll,MoveV,MoveA,LeftV,RightV,LeftA,RightA};
struct Result{int action;W file,error;Info info;};
struct Geometry{
    RECT preview{},ruler{},video{},audio{},scroll{},footer{};
    int width{},height{},split{};
};
static bool contains(RECT r,int x,int y){return x>=r.left&&x<r.right&&y>=r.top&&y<r.bottom;}
static void fill(HDC dc,RECT r,COLORREF c){SetDCBrushColor(dc,c);FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));}
static void line(HDC dc,int x,int y,int x2,int y2,COLORREF c){
    SetDCPenColor(dc,c);SelectObject(dc,GetStockObject(DC_PEN));MoveToEx(dc,x,y,nullptr);LineTo(dc,x2,y2);
}
static W timestamp(double t,bool precise=true){
    auto ms=(long long)std::llround(std::max(0.,t)*1000);
    wchar_t str[64];swprintf(str,64,precise?L"%02lld:%02lld.%03lld":L"%02lld:%02lld",ms/60000,ms/1000%60,ms%1000);return str;
}
class Editor{
public:
    HWND hwnd{};Project p;Preview preview;
    ~Editor(){cancel=true;if(worker.joinable())worker.join();if(font)DeleteObject(font);}
    void init(HWND w){hwnd=w;font=CreateFontW(-16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");SetTimer(w,1,16,nullptr);DragAcceptFiles(w,TRUE);}
    void importFile(const W& file,bool audio){
        if(busy || file.empty())return;
        if(!audio && !undo.empty() && MessageBoxW(hwnd,L"打开新视频将替换当前剪辑，继续吗？",L"轻剪",MB_YESNO|MB_ICONQUESTION)!=IDYES)return;
        if(audio && p.file.empty())return;
        pause();job(audio?Replace:Open,file);
    }
    LRESULT handle(UINT msg,WPARAM wp,LPARAM lp);
private:
    HFONT font{};Geometry g;bool full=false,playing=false,blade=false,linked=false,busy=false,showBlade=false;
    WINDOWPLACEMENT placement{sizeof(placement)};LONG_PTR savedStyle{};
    double scale=1,left=0,zoom=1,panX=0,panY=0,splitRatio=.66;
    double targetScale=1,targetZoom=1;POINT zoomAnchor{},viewAnchor{};
    double playStart=0;Clock::time_point playClock;
    Gesture gesture=Gesture::None;Project before;POINT down{},mouse{};double originalLeft{},originalX{},originalY{};int dragIndex=-1,insertAt=-1;bool moved=false;
    std::vector<Project> undo,redo;
    std::thread worker;std::atomic_bool cancel=false;W status;
    void invalidate(){InvalidateRect(hwnd,nullptr,FALSE);}
    void geometry(){
        RECT r;GetClientRect(hwnd,&r);g.width=r.right;g.height=r.bottom;
        int w=r.right,h=r.bottom;g.split=std::clamp(int(h*splitRatio),std::min(70,h/3),std::max(72,h-140));
        g.preview={0,0,w,full?h:g.split};
        int y=g.split+8,foot=h-33,scrollH=scale*p.end()>w-24?12:0;
        g.ruler={12,y,w-12,y+30};int trackTop=y+30,trackEnd=foot-scrollH;
        int mid=trackTop+(trackEnd-trackTop)*6/10;
        g.video={12,trackTop,w-12,mid};g.audio={12,mid+4,w-12,trackEnd};
        g.scroll={12,trackEnd,w-12,foot};g.footer={0,foot,w,h};clampScroll();
    }
    int trackWidth()const{return std::max(1,int(g.video.right-g.video.left));}
    void clampScroll(){left=std::clamp(left,0.,std::max(0.,p.end()-trackWidth()/scale));}
    int pixel(double t)const{return g.video.left+(int)std::clamp((t-left)*scale,-10000000.,10000000.);}
    double timeAt(int x)const{return std::clamp(left+(x-g.video.left)/scale,0.,p.end());}
    double snapped(int x)const{
        double t=timeAt(x),nearest=t,gap=8.01/scale;
        auto check=[&](double n){double diff=std::abs(n-t);if(diff<gap){nearest=n;gap=diff;}};
        check(p.time);check(0);double end=0;for(auto v:p.v){end+=v.duration();check(end);}for(auto a:p.a){check(a.start);check(a.end());}return nearest;
    }
    void sync(bool jump=true){preview.sync(p,playing,jump);invalidate();}
    void pause(){if(playing){playing=false;sync();}}
    void locate(double t){p.locate(t);sync();}
    void play(){if(busy||gesture!=Gesture::None||p.end()<=0)return;
        if(playing){pause();return;}if(p.time>=p.end()-.0001)p.locate(0);
        playing=true;playStart=p.time;playClock=Clock::now();sync();}
    void checkpoint(const Project& old){undo.push_back(old);redo.clear();}
    void history(bool back){auto& from=back?undo:redo;auto& to=back?redo:undo;if(from.empty())return;
        pause();auto oldAudio=p.sound;to.push_back(p);p=std::move(from.back());from.pop_back();
        if(oldAudio!=p.sound)preview.replace(p.sound);geometry();sync();}
    void job(int action,W file){
        if(busy)return;busy=true;cancel=false;auto project=p;
        status=action==Export?L"正在导出…":L"正在读取媒体…";invalidate();
        if(worker.joinable())worker.join();
        worker=std::thread([this,action,file,project]{
            auto res=std::make_unique<Result>();res->action=action;res->file=file;
            try{if(action==Export)render(project,file,cancel);else{
                res->info=probe(file,cancel);
                if(action==Open && (!res->info.width||!res->info.height))throw std::runtime_error("No video stream");
                if(action==Replace&&!res->info.audio)throw std::runtime_error("No audio stream");}}
            catch(const std::exception& e){res->error=wide(e.what());}
            if(PostMessageW(hwnd,Finished,0,(LPARAM)res.get()))res.release();
        });
    }
    void done(Result& res){
        if(worker.joinable())worker.join();busy=false;status.clear();
        if(!res.error.empty()){MessageBoxW(hwnd,res.error.c_str(),L"轻剪 · 操作失败",MB_OK|MB_ICONERROR);return;}
        if(res.action==Export){status=L"已导出 "+res.file;invalidate();return;}
        if(res.action==Replace){checkpoint(p);p.sound=res.file;p.soundDuration=res.info.duration;p.a={{0,0,p.soundDuration}};preview.replace(p.sound);}
        else {Project fresh;fresh.file=res.file;fresh.sourceDuration=res.info.duration;fresh.width=res.info.width;fresh.height=res.info.height;
            fresh.v={{0,fresh.sourceDuration,1,1}};if(res.info.audio){fresh.sound=res.file;fresh.soundDuration=fresh.sourceDuration;fresh.a={{0,0,fresh.soundDuration}};}
            preview.load(fresh);p=std::move(fresh);undo.clear();redo.clear();linked=blade=false;
            scale=targetScale=std::max(.00001,trackWidth()/p.end());left=panX=panY=0;zoom=targetZoom=1;
            SetWindowTextW(hwnd,(L"轻剪 · "+fs::path(p.file).filename().wstring()).c_str());}
        p.locate(p.time);geometry();sync();
    }
    W choose(bool save,bool audio=false){
        wchar_t file[32768]={};
        const wchar_t* filter=save?L"MP4 视频\0*.mp4\0Matroska 视频\0*.mkv\0":audio?L"音频文件\0*.mp3;*.wav;*.aac;*.m4a;*.flac;*.ogg;*.opus\0所有文件\0*.*\0":L"视频文件\0*.mkv;*.mp4;*.mov;*.avi;*.ts;*.webm;*.wmv;*.mpg\0所有文件\0*.*\0";
        OPENFILENAMEW of{sizeof(of)};of.hwndOwner=hwnd;of.lpstrFile=file;of.nMaxFile=32768;of.lpstrFilter=filter;
        of.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
        if(save){of.lpstrDefExt=L"mp4";if(!GetSaveFileNameW(&of))return {};}
        else if(!GetOpenFileNameW(&of))return {};
        return file;
    }
    void toggleFull(){
        if(!full){GetWindowPlacement(hwnd,&placement);savedStyle=GetWindowLongPtrW(hwnd,GWL_STYLE);
            MONITORINFO m{sizeof(m)};GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&m);full=true;
            SetWindowLongPtrW(hwnd,GWL_STYLE,WS_POPUP|WS_VISIBLE);
            SetWindowPos(hwnd,HWND_TOP,m.rcMonitor.left,m.rcMonitor.top,m.rcMonitor.right-m.rcMonitor.left,m.rcMonitor.bottom-m.rcMonitor.top,SWP_FRAMECHANGED);}
        else{full=false;SetWindowLongPtrW(hwnd,GWL_STYLE,savedStyle);SetWindowPlacement(hwnd,&placement);SetWindowPos(hwnd,nullptr,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOZORDER|SWP_FRAMECHANGED);}
        geometry();invalidate();
    }
    void action(int id){
        if(gesture!=Gesture::None || busy)return;
        if(id==Fullscreen){toggleFull();return;}
        if(id==Reset){zoom=targetZoom=1;panX=panY=0;invalidate();return;}
        if(id==Open||id==Replace){auto path=choose(false,id==Replace);if(!path.empty())importFile(path,id==Replace);return;}
        if(id==Link){linked=!linked;invalidate();return;}
        if(id==Undo||id==Redo){history(id==Undo);return;}
        if(p.file.empty())return;
        pause();auto old=p;
        if(id==Export){if(p.v.empty())return;auto f=choose(true);if(f.empty())return;
            auto same=[&](const W& input){std::error_code e;return !input.empty()&&fs::equivalent(f,input,e);};
            if(same(p.file)||same(p.sound)){MessageBoxW(hwnd,L"请选择与素材不同的输出文件。",L"轻剪",MB_OK);return;}job(Export,f);return;}
        if(id==Cut){if(!p.split(linked))return;}
        else if(id==Remove){if(p.audioLane&&p.ai>=0){p.a.erase(p.a.begin()+p.ai);p.locate(p.time);}
            else if(!p.audioLane&&p.vi>=0){auto t=p.vstart(p.vi);p.v.erase(p.v.begin()+p.vi);p.locate(t);}else return;}
        else if(p.vi>=0 && !p.audioLane){auto& c=p.v[p.vi];double src=c.in+(p.time-p.vstart(p.vi))*c.rate;
            if(id>=Rate1 && id<Rate1+7)c.rate=speeds[id-Rate1];else if(id>=Layout1&&id<=Layout4)c.layout=id==Layout1?1:id==Layout2?2:4;else return;
            p.locate(p.vstart(p.vi)+(src-c.in)/c.rate);}
        else return;
        checkpoint(old);geometry();sync();
    }
    void menu(int x,int y){
        HMENU m=CreatePopupMenu();auto add=[&](int id,const wchar_t* label,bool checked=false){AppendMenuW(m,MF_STRING|(checked?MF_CHECKED:0),id,label);};
        if(contains(g.preview,x,y)){add(Fullscreen,full?L"退出全屏  F11":L"全屏预览  F11");add(Reset,L"复原画面");}
        else if(contains(g.video,x,y) && p.videoAt(timeAt(x))>=0){pause();p.audioLane=false;locate(timeAt(x));
            auto c=p.v[p.vi];add(Layout1,L"原画面",c.layout==1);add(Layout2,L"左右双屏",c.layout==2);add(Layout4,L"田字四屏",c.layout==4);AppendMenuW(m,MF_SEPARATOR,0,nullptr);
            for(int i=0;i<7;i++){wchar_t name[20];swprintf(name,20,L"%g ×",speeds[i]);add(Rate1+i,name,c.rate==speeds[i]);}}
        else {if(contains(g.audio,x,y))add(Replace,L"更换 A1 音频");add(Open,L"打开视频  Ctrl+O");add(Export,L"导出视频  Ctrl+E");add(Undo,L"撤销  Ctrl+Z");add(Redo,L"重做  Ctrl+Shift+Z");add(Link,L"双轨联动切割",linked);}
        POINT at{x,y};ClientToScreen(hwnd,&at);int id=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,at.x,at.y,0,hwnd,nullptr);DestroyMenu(m);if(id)SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(id,0),0);
    }
    void paint(HDC out);
    void press(int x,int y);void motion(int x,int y);void release(int x,int y);
    bool tick();
};
void Editor::paint(HDC out){
    int w=g.width,h=g.height;if(w<1||h<1)return;
    HDC dc=CreateCompatibleDC(out);HBITMAP bmp=CreateCompatibleBitmap(out,w,h);auto old=SelectObject(dc,bmp);
    SetBkMode(dc,TRANSPARENT);SelectObject(dc,font);
    const COLORREF bg=RGB(24,29,37),panel=RGB(33,41,51),text=RGB(213,228,239),muted=RGB(163,181,196),gold=RGB(255,187,85);
    auto label=[&](int x,int y,W s,COLORREF col,int maxWidth){if(maxWidth<8)return;RECT rc{(LONG)x,(LONG)y-13,(LONG)x+maxWidth,(LONG)y+13};
        SetTextColor(dc,col);DrawTextW(dc,s.c_str(),-1,&rc,DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);};
    fill(dc,{0,0,w,h},bg);fill(dc,g.preview,RGB(12,16,21));
    if(preview.vindex>=0 && preview.vindex<(int)p.v.size())preview.paint(dc,g.preview,p.v[preview.vindex].layout,zoom,panX,panY);
    if(p.file.empty())label(std::max(5,w/2-90),g.preview.bottom/2,L"将视频拖到这里",muted,240);
    if(!full){
        fill(dc,{0,g.split,w,g.split+8},RGB(42,53,65));fill(dc,{w/2-17,g.split+3,w/2+17,g.split+5},RGB(109,128,147));
        fill(dc,g.ruler,RGB(24,31,40));fill(dc,g.video,panel);fill(dc,g.audio,panel);
        double major=1;double options[]={.01,.02,.05,.1,.2,.5,1,2,5,10,15,30,60,120,300,600,1800,3600,7200,86400};
        for(double d:options){major=d;if(d*scale>=96)break;}major=std::max(major,80/scale);
        auto limit=left+trackWidth()/scale;
        for(double t=std::floor(left/major)*major;t<=limit;t+=major){
            int x=pixel(t);if(x>=g.ruler.left){label(x+3,g.ruler.top+10,timestamp(t,major<1),muted,99);line(dc,x,g.ruler.bottom-8,x,g.ruler.bottom,muted);}
            for(int j=1;j<5;j++){int xx=pixel(t+major*j/5);if(xx>=g.ruler.left && xx<=g.ruler.right)line(dc,xx,g.ruler.bottom-4,xx,g.ruler.bottom,RGB(79,95,111));}}
        int saved=SaveDC(dc);IntersectClipRect(dc,g.video.left,g.video.top,g.video.right,g.audio.bottom);
        auto clip=[&](RECT lane,double a,double b,bool selected,bool audio,W title){
            int x=pixel(a),end=pixel(b);if(end<g.video.left||x>g.video.right)return;
            RECT rc{x,lane.top,end,lane.bottom};
            fill(dc,rc,audio?(selected?RGB(47,107,137):RGB(51,72,92)):(selected?RGB(26,119,105):RGB(49,75,92)));
            line(dc,x,lane.top,x,lane.bottom,muted);line(dc,end-1,lane.top,end-1,lane.bottom,muted);
            int l=std::max(x+6,(int)lane.left+4);label(l,(lane.top+lane.bottom)/2,title,text,end-l-4);};
        double start=0;for(size_t i=0;i<p.v.size();++i){auto c=p.v[i];wchar_t str[64];swprintf(str,64,L"V1   %zu   %g×",i+1,c.rate);clip(g.video,start,start+c.duration(),int(i)==p.vi&&(linked||!p.audioLane),false,str);start+=c.duration();}
        for(size_t i=0;i<p.a.size();++i){auto c=p.a[i];clip(g.audio,c.start,c.end(),int(i)==p.ai&&(linked||p.audioLane),true,L"A1   "+std::to_wstring(i+1)+L"   "+(p.file==p.sound?L"原声":fs::path(p.sound).filename().wstring()));}
        RestoreDC(dc,saved);
        auto marker=[&](int x,int y,int end,COLORREF color){if(x>=g.video.left&&x<=g.video.right)fill(dc,{x-1,y,x+1,end},color);};
        int x=pixel(p.time);marker(x,g.ruler.top+12,g.audio.bottom,gold);
        if(x>=g.ruler.left&&x<=g.ruler.right){POINT pp[]={{x-5,g.ruler.top+12},{x+5,g.ruler.top+12},{x,g.ruler.top+21}};SelectObject(dc,GetStockObject(DC_BRUSH));SetDCBrushColor(dc,gold);SelectObject(dc,GetStockObject(NULL_PEN));Polygon(dc,pp,3);}
        if(blade&&showBlade&&(contains(g.audio,mouse.x,mouse.y)||contains(g.video,mouse.x,mouse.y))){
            int sx=pixel(snapped(mouse.x));bool snap=std::abs(sx-mouse.x)>=1;auto color=snap?RGB(105,233,211):text;
            bool a=contains(g.audio,mouse.x,mouse.y);marker(sx,linked||!a?g.video.top:g.audio.top,linked||a?g.audio.bottom:g.video.bottom,color);
            label(sx+4,mouse.y-8,L"✂",color,38);}
        if(gesture==Gesture::MoveV && moved && insertAt>=0)marker(pixel(p.vstart(insertAt)),g.video.top,g.video.bottom,gold);
        if(g.scroll.bottom>g.scroll.top){fill(dc,g.scroll,RGB(27,34,43));int tw=trackWidth();double length=std::max(1.,p.end()*scale);
            int l=g.scroll.left+int(left*scale/length*tw),bar=std::max(4,int(tw*tw/length));fill(dc,{l,g.scroll.top+2,std::min((int)g.scroll.right,l+bar),g.scroll.bottom-2},RGB(83,103,122));}
        int cy=(g.footer.top+g.footer.bottom)/2;SetDCBrushColor(dc,text);SelectObject(dc,GetStockObject(DC_BRUSH));SelectObject(dc,GetStockObject(NULL_PEN));
        if(playing){fill(dc,{18,cy-7,22,cy+7},text);fill(dc,{26,cy-7,30,cy+7},text);}else{POINT pts[]={{18,cy-8},{18,cy+8},{31,cy}};Polygon(dc,pts,3);}
        label(48,cy,!status.empty()?status:(p.file.empty()?L"拖入视频或按 Ctrl+O 打开":timestamp(p.time)+L"   /   "+timestamp(p.end())),muted,w-60);
    }
    BitBlt(out,0,0,w,h,dc,0,0,SRCCOPY);SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);
}
void Editor::press(int x,int y){
    SetFocus(hwnd);if(busy)return;down=mouse={x,y};moved=false;insertAt=-1;dragIndex=-1;targetScale=scale;
    if(contains(g.preview,x,y)){gesture=Gesture::Pan;originalX=panX;originalY=panY;targetZoom=zoom;}
    else if(y>=g.split && y<g.ruler.top){gesture=Gesture::Divider;}
    else if(contains(g.scroll,x,y)){gesture=Gesture::Scroll;originalLeft=left;}
    else if(contains(g.footer,x,y)){if(x<44)play();return;}
    else if(!p.file.empty()){
        pause();before=p;bool inAudio=contains(g.audio,x,y),inVideo=contains(g.video,x,y);
        bool headHit=!blade&&std::abs(pixel(p.time)-x)<=4;
        if(headHit&&inVideo){int i=p.videoAt(timeAt(x));
            if(i>=0 && (std::abs(pixel(p.vstart(i))-x)<=5||std::abs(pixel(p.vstart(i)+p.v[i].duration())-x)<=5))
                headHit=false;}
        if(contains(g.ruler,x,y)||headHit||(!inAudio&&!inVideo)){gesture=Gesture::Seek;locate(timeAt(x));}
        else{
            p.audioLane=inAudio;double t=blade?snapped(x):timeAt(x);p.locate(t);
            if(blade){sync();action(Cut);return;}
            double a=0,b=0;
            if(inAudio && p.ai>=0){dragIndex=p.ai;a=p.a[p.ai].start;b=p.a[p.ai].end();}
            if(inVideo && p.vi>=0){dragIndex=p.vi;a=p.vstart(p.vi);b=a+p.v[p.vi].duration();}
            if(dragIndex<0)gesture=Gesture::Seek;
            else{int edge=std::min(7,std::max(1,(pixel(b)-pixel(a))/3));
                if(std::abs(pixel(a)-x)<=edge)gesture=inAudio?Gesture::LeftA:Gesture::LeftV;
                else if(std::abs(pixel(b)-x)<=edge)gesture=inAudio?Gesture::RightA:Gesture::RightV;
                else gesture=inAudio?Gesture::MoveA:Gesture::MoveV;}
            before=p;sync();
        }
    }
    if(gesture!=Gesture::None)SetCapture(hwnd);
}
void Editor::motion(int x,int y){
    mouse={x,y};showBlade=true;
    if(gesture==Gesture::None){if(blade)invalidate();return;}
    double delta=(x-down.x)/scale;
    if(gesture==Gesture::Seek){locate(timeAt(x));return;}
    if(gesture==Gesture::Pan){panX=originalX+x-down.x;panY=originalY+y-down.y;invalidate();return;}
    if(gesture==Gesture::Divider){splitRatio=double(y)/std::max(1,g.height);geometry();invalidate();return;}
    if(gesture==Gesture::Scroll){left=originalLeft+(x-down.x)*p.end()/trackWidth();clampScroll();invalidate();return;}
    if(!moved && abs(x-down.x)<4)return;moved=true;int i=dragIndex;if(i<0)return;
    if(gesture==Gesture::MoveV){insertAt=0;double t=timeAt(x),a=0;for(auto v:p.v){if(t<a+v.duration()/2)break;++insertAt;a+=v.duration();}invalidate();return;}
    if(gesture==Gesture::LeftV||gesture==Gesture::RightV){auto c=before.v[i];double min=std::min(.01,c.out-c.in);
        if(gesture==Gesture::LeftV)c.in=std::clamp(c.in+delta*c.rate,0.,c.out-min);
        else c.out=std::clamp(c.out+delta*c.rate,c.in+min,p.sourceDuration);
        p.v[i]=c;p.locate(p.vstart(i)+(gesture==Gesture::LeftV?0:std::max(0.,c.duration()-.001)));p.vi=i;
    }else{auto c=before.a[i];double previous=i?before.a[i-1].end():0;double next=i+1<(int)p.a.size()?before.a[i+1].start:1.e12;
        double min=std::min(.01,c.out-c.in);double t=before.time;
        if(gesture==Gesture::LeftA){double d=std::clamp(delta,std::max(previous-c.start,-c.in),c.out-c.in-min);c.start+=d;c.in+=d;t=c.start;}
        else if(gesture==Gesture::RightA){c.out=std::clamp(c.out+delta,c.in+min,std::min(p.soundDuration,c.in+next-c.start));t=c.end()-.000001;}
        else{c.start=std::clamp(c.start+delta,previous,next-(c.out-c.in));t+=c.start-before.a[i].start;}
        p.a[i]=c;p.locate(t);p.ai=i;}
    geometry();sync();
}
void Editor::release(int x,int y){
    if(gesture==Gesture::None)return;auto mode=gesture;motion(x,y);
    if(moved&&mode==Gesture::MoveV && insertAt>=0){int dest=insertAt-(insertAt>dragIndex);if(dest!=dragIndex){
        auto c=p.v[dragIndex];double offset=before.time-before.vstart(dragIndex);
        p.v.erase(p.v.begin()+dragIndex);p.v.insert(p.v.begin()+dest,c);p.locate(p.vstart(dest)+offset);checkpoint(before);}}
    else if(moved&&(mode==Gesture::MoveA||mode==Gesture::LeftA||mode==Gesture::RightA||mode==Gesture::LeftV||mode==Gesture::RightV))checkpoint(before);
    gesture=Gesture::None;ReleaseCapture();geometry();sync();
}
bool Editor::tick(){
    preview.service();bool redraw=preview.changed.exchange(false);
    if(playing){p.locate(playStart+std::chrono::duration<double>(Clock::now()-playClock).count());if(p.time>=p.end())playing=false;
        preview.sync(p,playing,false);redraw=true;}
    auto ease=[](double a,double b){return std::abs(std::log(b/a))<.002?b:a*std::pow(b/a,.32);};
    if(scale!=targetScale){double t=timeAt(zoomAnchor.x);scale=ease(scale,targetScale);left=t-(zoomAnchor.x-g.video.left)/scale;geometry();redraw=true;}
    if(zoom!=targetZoom){double z=ease(zoom,targetZoom),f=z/zoom;double x=viewAnchor.x-g.width/2.,y=viewAnchor.y-g.preview.bottom/2.;
        panX=x+(panX-x)*f;panY=y+(panY-y)*f;zoom=z;redraw=true;}
    return redraw;
}
LRESULT Editor::handle(UINT m,WPARAM w,LPARAM l){
    int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);
    switch(m){
    case WM_COMMAND:if(!l)action(LOWORD(w));return 0;
    case WM_ERASEBKGND:return 1;
    case WM_SIZE:geometry();invalidate();return 0;
    case WM_PAINT:{PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);paint(dc);EndPaint(hwnd,&ps);return 0;}
    case WM_GETMINMAXINFO:{
        auto mm=reinterpret_cast<MINMAXINFO*>(l);
        mm->ptMinTrackSize={500,320};return 0;}
    case WM_SETCURSOR:{
        if(LOWORD(l)!=HTCLIENT)break;
        POINT pt;GetCursorPos(&pt);ScreenToClient(hwnd,&pt);
        LPCWSTR cursor=IDC_ARROW;
        if(!full && pt.y>=g.split && pt.y<g.ruler.top)cursor=IDC_SIZENS;
        else if(!full && (contains(g.video,pt.x,pt.y)||contains(g.audio,pt.x,pt.y))){
            if(blade)cursor=IDC_CROSS;
            else {double t=timeAt(pt.x),a=-1,b=-1;
                if(contains(g.video,pt.x,pt.y)){int i=p.videoAt(t);if(i>=0){a=p.vstart(i);b=a+p.v[i].duration();}}
                else {int i=p.audioAt(t);if(i>=0){a=p.a[i].start;b=p.a[i].end();}}
                if(a>=0 && std::min(abs(pixel(a)-pt.x),abs(pixel(b)-pt.x))<=6)cursor=IDC_SIZEWE;}}
        SetCursor(LoadCursorW(nullptr,cursor));return TRUE;}
    case WM_TIMER:if(tick())invalidate();return 0;
    case WM_LBUTTONDOWN:press(x,y);return 0;
    case WM_LBUTTONUP:release(x,y);return 0;
    case WM_MOUSEMOVE:{TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};TrackMouseEvent(&track);motion(x,y);return 0;}
    case WM_MOUSELEAVE:showBlade=false;invalidate();return 0;
    case WM_CAPTURECHANGED:if(gesture!=Gesture::None){if(moved && dragIndex>=0)p=before;gesture=Gesture::None;sync();}return 0;
    case WM_LBUTTONDBLCLK:if(contains(g.preview,x,y))action(Reset);else if(contains(g.audio,x,y)&&!blade)action(Replace);else press(x,y);return 0;
    case WM_RBUTTONUP:if(!busy)menu(x,y);return 0;
    case WM_MOUSEWHEEL:{if(p.file.empty()||gesture!=Gesture::None)return 0;POINT pt{x,y};ScreenToClient(hwnd,&pt);double d=GET_WHEEL_DELTA_WPARAM(w)/120.;
        if(contains(g.preview,pt.x,pt.y)){viewAnchor=pt;targetZoom=std::clamp(targetZoom*std::pow(1.10,d),.25,8.);}
        else{zoomAnchor=pt;targetScale=std::clamp(targetScale*std::pow(1.08,d),std::min(scale,40./std::max(.001,p.end())),std::max(10000.,scale));}return 0;}
    case WM_KEYDOWN:{bool ctrl=GetKeyState(VK_CONTROL)<0,shift=GetKeyState(VK_SHIFT)<0;
        if(w==VK_ESCAPE&&full){toggleFull();return 0;}if(w==VK_F11){toggleFull();return 0;}
        if(busy||gesture!=Gesture::None)return 0;
        if(ctrl){if(w=='O')action(Open);if(w=='E')action(Export);if(w=='Z')action(shift?Redo:Undo);if(w=='K')action(Cut);}
        else if(w==VK_SPACE){if(!(l&(1L<<30)))play();}else if(w=='C'||w=='V'){blade=w=='C';invalidate();}
        else if(w=='S')action(Cut);else if(w==VK_DELETE)action(Remove);else if(w==VK_LEFT||w==VK_RIGHT){pause();locate(p.time+(w==VK_LEFT?-.01:.01));}return 0;}
    case WM_DROPFILES:{HDROP drop=(HDROP)w;POINT pt{};DragQueryPoint(drop,&pt);wchar_t file[32768];if(DragQueryFileW(drop,0,file,32768))importFile(file,!full&&!p.file.empty()&&contains(g.audio,pt.x,pt.y));DragFinish(drop);return 0;}
    case Finished:{std::unique_ptr<Result> res((Result*)l);done(*res);return 0;}
    case WM_CLOSE:if(busy && MessageBoxW(hwnd,L"取消当前任务并退出？",L"轻剪",MB_YESNO|MB_ICONQUESTION)!=IDYES)return 0;cancel=true;DestroyWindow(hwnd);return 0;
    case WM_DESTROY:KillTimer(hwnd,1);PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,m,w,l);
}
static LRESULT CALLBACK windowProc(HWND h,UINT m,WPARAM w,LPARAM l){
    auto e=(Editor*)GetWindowLongPtrW(h,GWLP_USERDATA);
    if(m==WM_NCCREATE){e=(Editor*)((CREATESTRUCTW*)l)->lpCreateParams;e->hwnd=h;SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)e);}
    if(!e)return DefWindowProcW(h,m,w,l);
    try{return e->handle(m,w,l);}catch(const std::exception& ex){MessageBoxW(h,wide(ex.what()).c_str(),L"轻剪",MB_ICONERROR);return 0;}
}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,PWSTR,int show){
    try{
        SetProcessDPIAware();SetEnvironmentVariableW(L"VLC_PLUGIN_PATH",(appDir()/L"plugins").c_str());
        Editor editor;WNDCLASSW wc{};wc.style=CS_DBLCLKS;wc.hInstance=inst;wc.lpfnWndProc=windowProc;wc.lpszClassName=L"QingJianNativeEditor";
        wc.hIcon=LoadIconW(inst,MAKEINTRESOURCEW(1));wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);
        auto h=CreateWindowExW(0,wc.lpszClassName,L"轻剪",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,980,640,nullptr,nullptr,inst,&editor);
        if(!h)return 1;editor.init(h);ShowWindow(h,show);UpdateWindow(h);
        int argc=0;auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);if(argc>1)editor.importFile(argv[1],false);LocalFree(argv);
        MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}return 0;
    }catch(const std::exception& ex){MessageBoxW(nullptr,wide(ex.what()).c_str(),L"轻剪启动失败",MB_ICONERROR);return 1;}
}
