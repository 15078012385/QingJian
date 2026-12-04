#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include <string>
struct Video { double in,out,rate=1; int layout=1; double duration() const{return (out-in)/rate;} };
struct Audio { double start,in,out; double end() const{return start+out-in;} };
struct Project {
    std::wstring file,sound; double sourceDuration=0,soundDuration=0,time=0;
    int width=0,height=0,vi=-1,ai=-1; bool audioLane=false;
    std::vector<Video> v;std::vector<Audio> a;
    double vstart(int i) const {double t=0;for(int j=0;j<i;j++)t+=v[j].duration();return t;}
    double vend() const{return vstart((int)v.size());}
    double end() const{return std::max(vend(),a.empty()?0.:a.back().end());}
    int videoAt(double t) const {double x=0;for(size_t i=0;i<v.size();++i){x+=v[i].duration();if(t<x-1e-8)return (int)i;}return -1;}
    int audioAt(double t) const {for(size_t i=0;i<a.size();++i)if(t>=a[i].start && t<a[i].end()-1e-8)return (int)i;return -1;}
    void locate(double t){time=std::clamp(t,0.,end());vi=videoAt(time);ai=audioAt(time);}
    bool split(bool linked){
        bool changed=false;int i=videoAt(time);
        if(i>=0 && (linked||!audioLane)){auto c=v[i];double p=c.in+(time-vstart(i))*c.rate;
            if(p>c.in+.001 && p<c.out-.001){v[i].out=p;c.in=p;v.insert(v.begin()+i+1,c);changed=true;}}
        i=audioAt(time);
        if(i>=0 && (linked||audioLane)){auto c=a[i];double p=c.in+time-c.start;
            if(p>c.in+.001 && p<c.out-.001){a[i].out=p;c.start=time;c.in=p;a.insert(a.begin()+i+1,c);changed=true;}}
        locate(time);return changed;
    }
};
