// Mb sonic FX - FXR Stereo Dual Mono Digital Effects Processor
// 32-bit (x86) Windows DLL. Sade C API (stdcall), 32-bit float isleme.
// Parametreler: 0 BANK, 1 PRESET, 2 REVERB TIME, 3 INPUT, 4 MIX, 5 OUTPUT
// -> 6 parametre = 6 vokal preseti. Preset adi ekranda (pencerede) yazilir.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#define FXR_API extern "C" __declspec(dllexport)

enum { P_BANK = 0, P_PRESET, P_REVTIME, P_INPUT, P_MIX, P_OUTPUT, P_COUNT };

struct Preset {
    const char* name;
    int bank, preset;            // on paneldeki BANK (1-17) ve PRESET konumu
    float revTime, in, mix, out; // 0..10 knob degerleri
    float room, damp, preDelayMs;
    float dlyMs, dlyFb, pingpong;
    float chDepthMs, chRateHz;
};

// 6 parametre = 6 vokal preseti
static const Preset kPresets[P_COUNT] = {
    // name               bk pr  rev  in   mix  out  room damp pre  dly  fb   pp   chD  chR
    {"1 Vocal Plate",      1, 1, 5.5f, 6.f, 3.0f, 6.f, .85f,.35f, 10.f,   0.f,.0f,0.f, 0.0f,0.0f},
    {"2 Vocal Hall",       2, 2, 8.0f, 6.f, 3.5f, 6.f, .95f,.45f, 25.f,   0.f,.0f,0.f, 0.0f,0.0f},
    {"3 Slapback Vox",     5, 3, 2.0f, 6.f, 3.0f, 6.f, .60f,.50f,  0.f, 110.f,.15f,0.f, 0.0f,0.0f},
    {"4 Wide Chorus Vox",  8, 4, 4.0f, 6.f, 3.5f, 6.f, .75f,.40f,  5.f,   0.f,.0f,0.f, 6.0f,0.6f},
    {"5 PingPong Echo Vox",10,5, 4.5f, 6.f, 3.0f, 6.f, .80f,.40f, 15.f, 320.f,.45f,1.f, 0.0f,0.0f},
    {"6 Tight Vocal Room", 3, 6, 1.5f, 6.f, 2.5f, 6.f, .55f,.55f,  0.f,   0.f,.0f,0.f, 0.0f,0.0f},
};

struct Comb { std::vector<float> b; int i = 0; float lp = 0;
    void init(int n){ b.assign(n,0.f); i=0; lp=0; }
    float run(float x,float fb,float damp){
        float y=b[i]; lp=y*(1-damp)+lp*damp; b[i]=x+lp*fb; if(++i>=(int)b.size()) i=0; return y; } };
struct AllP { std::vector<float> b; int i = 0;
    void init(int n){ b.assign(n,0.f); i=0; }
    float run(float x){ float y=b[i]; float o=y-x; b[i]=x+y*0.5f; if(++i>=(int)b.size()) i=0; return o; } };
struct Dly { std::vector<float> b; int w = 0;
    void init(int n){ b.assign(n,0.f); w=0; }
    float read(float d){ int n=b.size(); float p=w-d; while(p<0)p+=n; int i0=(int)p; int i1=(i0+1)%n; float f=p-i0; return b[i0%n]*(1-f)+b[i1]*f; }
    void push(float x){ b[w]=x; if(++w>=(int)b.size()) w=0; } };

struct Engine {
    float sr = 44100.f;
    float p[P_COUNT] = {1,1,5,6,3,6};
    int cur = 0;
    Comb cL[4], cR[4]; AllP aL[2], aR[2];
    Dly pre[2], dl[2], ch[2];
    float lfo = 0;
    HWND wnd = nullptr; HANDLE th = nullptr; volatile bool run = false;

    void init(float fs){
        sr = fs; const int cl[4]={1116,1188,1277,1356}; const int al[2]={556,441};
        for(int i=0;i<4;i++){ int n=(int)(cl[i]*sr/44100.f); cL[i].init(n); cR[i].init(n+(int)(23*sr/44100.f)); }
        for(int i=0;i<2;i++){ int n=(int)(al[i]*sr/44100.f); aL[i].init(n); aR[i].init(n+(int)(11*sr/44100.f)); }
        for(int c=0;c<2;c++){ pre[c].init((int)sr/2); dl[c].init((int)(sr*2)); ch[c].init((int)(sr*0.1f)); }
    }
    void load(int idx){
        if(idx<0||idx>=P_COUNT) return; cur=idx; const Preset& s=kPresets[idx];
        p[P_BANK]=(float)s.bank; p[P_PRESET]=(float)s.preset; p[P_REVTIME]=s.revTime;
        p[P_INPUT]=s.in; p[P_MIX]=s.mix; p[P_OUTPUT]=s.out;
    }
    void process(const float* iL,const float* iR,float* oL,float* oR,int n){
        const Preset& s=kPresets[cur];
        float inG=p[P_INPUT]/6.f, outG=p[P_OUTPUT]/6.f, mix=p[P_MIX]/10.f*1.0f;
        float fb=(0.70f+0.28f*(p[P_REVTIME]/10.f))*s.room/0.95f; if(fb>0.98f) fb=0.98f;
        float preS=s.preDelayMs*sr/1000.f, dlyS=s.dlyMs*sr/1000.f;
        float chD=s.chDepthMs*sr/1000.f, chBase=chD+2.f;
        for(int k=0;k<n;k++){
            float xl=iL[k]*inG, xr=(iR?iR[k]:iL[k])*inG;
            float dl_=xl, dr_=xr;
            if(s.chDepthMs>0){ // stereo chorus
                lfo+=6.2831853f*s.chRateHz/sr; if(lfo>6.2831853f) lfo-=6.2831853f;
                ch[0].push(xl); ch[1].push(xr);
                dl_=0.5f*(xl+ch[0].read(chBase+chD*sinf(lfo)));
                dr_=0.5f*(xr+ch[1].read(chBase+chD*sinf(lfo+1.5708f)));
            }
            float wl=dl_, wr=dr_;
            if(s.dlyMs>0){ // slapback / ping-pong
                float eL=dl[0].read(dlyS), eR=dl[1].read(dlyS);
                if(s.pingpong>0.5f){ dl[0].push(dr_*0.5f+dl_*0.5f*0+eR*s.dlyFb); dl[1].push(eL*s.dlyFb); wl+=eL*0.7f; wr+=eR*0.7f; }
                else { dl[0].push(dl_+eL*s.dlyFb); dl[1].push(dr_+eR*s.dlyFb); wl+=eL*0.7f; wr+=eR*0.7f; }
            }
            float rin=(wl+wr)*0.5f*0.15f;
            if(preS>0){ pre[0].push(rin); rin=pre[0].read(preS); }
            float rl=0, rr=0;
            for(int i=0;i<4;i++){ rl+=cL[i].run(rin,fb,s.damp); rr+=cR[i].run(rin,fb,s.damp); }
            for(int i=0;i<2;i++){ rl=aL[i].run(rl); rr=aR[i].run(rr); }
            float wetL=wl*0.5f+rl*1.2f, wetR=wr*0.5f+rr*1.2f;
            oL[k]=(xl*(1-mix)+wetL*mix)*outG;
            oR[k]=(xr*(1-mix)+wetR*mix)*outG;
        }
    }
};

// ---------------- Ekran (preset adi gosterimi) ----------------
static LRESULT CALLBACK WndProc(HWND h,UINT m,WPARAM w,LPARAM l){
    Engine* e=(Engine*)GetWindowLongPtr(h,GWLP_USERDATA);
    switch(m){
    case WM_CREATE: SetTimer(h,1,50,nullptr); return 0;
    case WM_TIMER: InvalidateRect(h,nullptr,FALSE); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc=BeginPaint(h,&ps); RECT r; GetClientRect(h,&r);
        HBRUSH bg=CreateSolidBrush(RGB(10,10,10)); FillRect(dc,&r,bg); DeleteObject(bg);
        SetBkMode(dc,TRANSPARENT);
        HFONT big=CreateFontA(34,0,0,0,FW_BOLD,0,0,0,0,0,0,CLEARTYPE_QUALITY,0,"Segoe UI");
        HFONT sm =CreateFontA(18,0,0,0,FW_NORMAL,0,0,0,0,0,0,CLEARTYPE_QUALITY,0,"Segoe UI");
        SelectObject(dc,sm); SetTextColor(dc,RGB(150,150,150));
        TextOutA(dc,14,8,"Mb sonic FX  |  FXR  STEREO DUAL MONO DIGITAL EFFECTS PROCESSOR",66);
        if(e){
            const Preset& s=kPresets[e->cur]; char t[160];
            SelectObject(dc,big); SetTextColor(dc,RGB(80,255,60));
            TextOutA(dc,14,40,s.name,(int)strlen(s.name));
            SelectObject(dc,sm); SetTextColor(dc,RGB(220,220,220));
            int n=sprintf(t,"BANK %d   PRESET %d   REVERB TIME %.1f",(int)e->p[0],(int)e->p[1],e->p[2]);
            TextOutA(dc,14,92,t,n);
            n=sprintf(t,"INPUT %.1f   MIX %.1f   OUTPUT %.1f",e->p[3],e->p[4],e->p[5]);
            TextOutA(dc,14,116,t,n);
            // preset listesi
            for(int i=0;i<P_COUNT;i++){
                SetTextColor(dc,i==e->cur?RGB(80,255,60):RGB(110,110,110));
                TextOutA(dc,14,150+i*22,kPresets[i].name,(int)strlen(kPresets[i].name));
            }
        }
        DeleteObject(big); DeleteObject(sm); EndPaint(h,&ps); return 0; }
    case WM_KEYDOWN: if(e){ if(w==VK_UP) e->load((e->cur+P_COUNT-1)%P_COUNT);
                              if(w==VK_DOWN) e->load((e->cur+1)%P_COUNT); } return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0; }
    return DefWindowProcA(h,m,w,l);
}
static DWORD WINAPI UiThread(LPVOID a){
    Engine* e=(Engine*)a; WNDCLASSA wc{}; wc.lpfnWndProc=WndProc; wc.hInstance=GetModuleHandle(0);
    wc.lpszClassName="FXR_Display"; wc.hCursor=LoadCursor(0,IDC_ARROW); RegisterClassA(&wc);
    e->wnd=CreateWindowExA(WS_EX_TOOLWINDOW,wc.lpszClassName,"FXR - Mb sonic FX",
        WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_VISIBLE,100,100,520,330,0,0,wc.hInstance,0);
    SetWindowLongPtr(e->wnd,GWLP_USERDATA,(LONG_PTR)e);
    MSG m; while(GetMessage(&m,0,0,0)>0){ TranslateMessage(&m); DispatchMessage(&m); }
    return 0;
}

// ---------------- Disa aktarilan C API ----------------
FXR_API void* __stdcall FXR_Create(float sampleRate){ Engine* e=new Engine(); e->init(sampleRate); e->load(0); return e; }
FXR_API void  __stdcall FXR_Destroy(void* h){ Engine* e=(Engine*)h; if(!e) return;
    if(e->wnd) PostMessage(e->wnd,WM_CLOSE,0,0); delete e; }
FXR_API void  __stdcall FXR_Process(void* h,const float* inL,const float* inR,float* outL,float* outR,int n){
    ((Engine*)h)->process(inL,inR,outL,outR,n); }
FXR_API void  __stdcall FXR_SetParam(void* h,int id,float v){ Engine* e=(Engine*)h;
    if(id<0||id>=P_COUNT) return; if(v<0) v=0; e->p[id]=v; }
FXR_API float __stdcall FXR_GetParam(void* h,int id){ return (id>=0&&id<P_COUNT)?((Engine*)h)->p[id]:0.f; }
FXR_API int   __stdcall FXR_GetParamCount(){ return P_COUNT; }
FXR_API int   __stdcall FXR_GetPresetCount(){ return P_COUNT; }
FXR_API void  __stdcall FXR_LoadPreset(void* h,int idx){ ((Engine*)h)->load(idx); }
FXR_API int   __stdcall FXR_GetCurrentPreset(void* h){ return ((Engine*)h)->cur; }
FXR_API const char* __stdcall FXR_GetPresetName(int idx){ return (idx>=0&&idx<P_COUNT)?kPresets[idx].name:""; }
FXR_API void  __stdcall FXR_ShowDisplay(void* h){ Engine* e=(Engine*)h; if(!e->th) e->th=CreateThread(0,0,UiThread,e,0,0); }

BOOL WINAPI DllMain(HINSTANCE,DWORD,LPVOID){ return TRUE; }
