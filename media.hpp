#pragma once
#include "timeline.hpp"
#include <windows.h>
#include <filesystem>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <atomic>
namespace fs=std::filesystem;
using W=std::wstring;
inline W number(double n){std::wostringstream s;s<<std::fixed<<std::setprecision(8)<<n;return s.str();}
inline W quote(const W& s){W t=L"\"";size_t b=0;for(auto c:s){if(c==L'\\'){++b;continue;}if(c==L'"')t.append(b+1,L'\\');t.append(b,L'\\');b=0;t+=c;}return t+W(2*b,L'\\')+L"\"";}
inline fs::path appDir(){wchar_t b[32768];DWORD n=GetModuleFileNameW(nullptr,b,32768);return fs::path(W(b,n)).parent_path();}
inline std::string utf8(const W& w){int n=WideCharToMultiByte(CP_UTF8,0,w.data(),(int)w.size(),nullptr,0,nullptr,nullptr);std::string s(n,0);WideCharToMultiByte(CP_UTF8,0,w.data(),(int)w.size(),s.data(),n,nullptr,nullptr);return s;}
inline W wide(const std::string& s){int n=MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),nullptr,0);W w(n,0);MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),w.data(),n);return w;}
struct Handle {HANDLE h=nullptr;~Handle(){if(h && h!=INVALID_HANDLE_VALUE)CloseHandle(h);}Handle()=default;Handle(const Handle&)=delete;};
inline std::string run(const W& exe,const std::vector<W>& args,const fs::path& cwd,std::atomic_bool& cancel){
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};Handle rd,wr,input,process,thread;
    if(!CreatePipe(&rd.h,&wr.h,&sa,0))throw std::runtime_error("CreatePipe");
    SetHandleInformation(rd.h,HANDLE_FLAG_INHERIT,0);
    input.h=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr);
    STARTUPINFOW si{sizeof(si)};si.dwFlags=STARTF_USESTDHANDLES;si.hStdInput=input.h;si.hStdOutput=si.hStdError=wr.h;
    auto path=appDir()/L"tools"/exe;W cmd=quote(path.wstring());for(auto& x:args)cmd+=L" "+quote(x);
    PROCESS_INFORMATION pi{};if(!CreateProcessW(path.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,cwd.empty()?nullptr:cwd.c_str(),&si,&pi))throw std::runtime_error("Cannot launch bundled FFmpeg tool");
    process.h=pi.hProcess;thread.h=pi.hThread;CloseHandle(wr.h);wr.h=nullptr;
    std::string text;char buf[4096];
    for(;;){DWORD bytes=0,n=0;
        if(cancel)TerminateProcess(process.h,1);
        if(PeekNamedPipe(rd.h,nullptr,0,nullptr,&bytes,nullptr)&&bytes){
            if(ReadFile(rd.h,buf,std::min<DWORD>(bytes,sizeof(buf)),&n,nullptr)){text.append(buf,n);if(text.size()>65536)text.erase(0,32768);}continue;}
        if(WaitForSingleObject(process.h,10)==WAIT_OBJECT_0){
            DWORD finalBytes=0;
            if(!PeekNamedPipe(rd.h,nullptr,0,nullptr,&finalBytes,nullptr)||!finalBytes)break;
        }
    }
    DWORD code=0;GetExitCodeProcess(process.h,&code);if(code)throw std::runtime_error(text.empty()?"FFmpeg process failed":text);return text;
}
struct Info{double duration=0;int width=0,height=0;bool audio=false;};
inline Info probe(const W& file,std::atomic_bool& cancel){
    auto txt=run(L"ffprobe.exe",{L"-v",L"error",L"-show_entries",L"stream=codec_type,width,height:format=duration",L"-of",L"default=noprint_wrappers=1",file},{},cancel);
    Info i;std::istringstream s(txt);std::string line;while(std::getline(s,line)){
        if(line.starts_with("duration="))i.duration=std::stod(line.substr(9));
        if(!i.width && line.starts_with("width="))i.width=std::stoi(line.substr(6));
        if(!i.height && line.starts_with("height="))i.height=std::stoi(line.substr(7));
        if(line.starts_with("codec_type=audio"))i.audio=true;}
    if(!(i.duration>0))throw std::runtime_error("Missing media duration");return i;
}
inline W layoutFilter(int layout){W base=L"pad=ceil(iw/4)*4:ceil(ih/4)*4,format=yuv444p";
    if(layout==1)return base+L",format=yuv420p";
    base+=L",scale=iw/2:ih/2,split[l][r];[l][r]hstack";
    return base+(layout==2?L",pad=iw:ih*2:0:(oh-ih)/2,format=yuv420p":L",split[t][b];[t][b]vstack,format=yuv420p");
}
inline void render(const Project& p,const fs::path& dst,std::atomic_bool& cancel){
    auto tmp=dst.parent_path()/(L".quickcut-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(tmp))throw std::runtime_error("Cannot create export folder");
    struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}}cleanup{tmp};
    auto ff=[&](std::vector<W> args){args.insert(args.begin(),{L"-nostdin",L"-v",L"error"});run(L"ffmpeg.exe",args,tmp,cancel);};
    std::ofstream videos(tmp/"video.txt");double tail=p.end()-p.vend();
    for(size_t i=0;i<p.v.size();++i){auto v=p.v[i];auto name="v"+std::to_string(i)+".mkv";W filter=layoutFilter(v.layout)+L",setpts=(PTS-STARTPTS)/"+number(v.rate);
        if(i+1==p.v.size()&&tail>.001)filter+=L",tpad=stop_duration="+number(tail)+L":stop_mode=add:color=black";
        ff({L"-ss",number(v.in),L"-t",number(v.out-v.in),L"-i",p.file,L"-map",L"0:v:0",L"-vf",filter,L"-c:v",L"libx264",L"-preset",L"veryfast",L"-crf",L"18",wide(name)});
        videos<<"file '"<<name<<"'\n";}
    videos.close();std::vector<W> mux={L"-f",L"concat",L"-i",L"video.txt"};
    if(!p.a.empty()){std::ofstream list(tmp/"audio.txt");int n=0;double cursor=0;
        auto part=[&](std::vector<W> args){auto name="a"+std::to_string(n++)+".flac";args.insert(args.end(),{L"-ar",L"48000",L"-ac",L"2",L"-sample_fmt",L"s16",L"-c:a",L"flac",wide(name)});ff(args);list<<"file '"<<name<<"'\n";};
        for(auto a:p.a){if(a.start>cursor+.0001)part({L"-f",L"lavfi",L"-i",L"anullsrc=r=48000:cl=stereo",L"-t",number(a.start-cursor)});
            part({L"-ss",number(a.in),L"-i",p.sound,L"-map",L"0:a:0",L"-t",number(a.out-a.in)});cursor=a.end();}
        list.close();mux.insert(mux.end(),{L"-f",L"concat",L"-i",L"audio.txt",L"-map",L"0:v:0",L"-map",L"1:a:0",L"-c:v",L"copy",L"-af",L"apad",L"-c:a",L"aac",L"-shortest"});
    }else mux.insert(mux.end(),{L"-c",L"copy"});
    W output=L"result"+dst.extension().wstring();mux.push_back(output);ff(mux);
    if(!MoveFileExW((tmp/output).c_str(),dst.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Cannot save output");
}
