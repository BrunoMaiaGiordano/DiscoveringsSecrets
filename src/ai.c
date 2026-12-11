/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ai.h"
#include "core.h"
#include "image_decode.h"
#include <stdlib.h>
#include <string.h>
#define SIDE 224u
#define PIXELS (SIDE*SIDE)
#define FRAME_LIMIT 32u
static int ortok(StpAI *a,OrtStatus *s) { if(!s)return 1; OutputDebugStringA(a->api->GetErrorMessage(s));a->api->ReleaseStatus(s);return 0; }
/* Keep the CPU runtime linked normally. Load the optional GPU runtime by its
   absolute path, never from the evidence directory or current directory. */
typedef const OrtApiBase *(ORT_API_CALL *GetOrtBase)(void);
typedef OrtStatus *(ORT_API_CALL *AppendDml)(OrtSessionOptions *,int);
static int open_session(StpAI *a,const OrtApi *api,int gpu){
    OrtSessionOptions *opts=NULL;int ok=0;a->api=api;if(!api)return 0;
    if(!ortok(a,api->CreateEnv(ORT_LOGGING_LEVEL_WARNING,"DS",&a->env))||
       !ortok(a,api->DisableTelemetryEvents(a->env))||
       !ortok(a,api->CreateSessionOptions(&opts))||
       !ortok(a,api->SetSessionGraphOptimizationLevel(opts,ORT_ENABLE_ALL)))goto done;
    if(a->cpu_threads>0&&!ortok(a,api->SetIntraOpNumThreads(opts,a->cpu_threads)))goto done;
    if(gpu){
        AppendDml append=(AppendDml)GetProcAddress(a->gpu_module,"OrtSessionOptionsAppendExecutionProvider_DML");
        if(!append||!ortok(a,api->DisableMemPattern(opts))||
           !ortok(a,api->SetSessionExecutionMode(opts,ORT_SEQUENTIAL))||!ortok(a,append(opts,0)))goto done;
    }
    if(!ortok(a,api->CreateSession(a->env,a->model,opts,&a->session))||
       !ortok(a,api->CreateCpuMemoryInfo(OrtArenaAllocator,OrtMemTypeDefault,&a->memory)))goto done;
    a->gpu_active=gpu;ok=1;
done:if(opts)api->ReleaseSessionOptions(opts);return ok;
}
static void close_session(StpAI *a){
    if(a->api){if(a->memory)a->api->ReleaseMemoryInfo(a->memory);if(a->session)a->api->ReleaseSession(a->session);if(a->env)a->api->ReleaseEnv(a->env);}
    a->memory=NULL;a->session=NULL;a->env=NULL;a->api=NULL;a->gpu_active=0;
    if(a->gpu_module){FreeLibrary(a->gpu_module);a->gpu_module=NULL;}
}
int stp_ai_open(StpAI *a,const wchar_t *model,int analysis_mode,int use_gpu,int cpu_threads) {
    memset(a,0,sizeof(*a));a->analysis_mode=analysis_mode;a->model=model;a->cpu_threads=cpu_threads;
    if(FAILED(CoCreateInstance(&CLSID_WICImagingFactory,NULL,CLSCTX_INPROC_SERVER,&IID_IWICImagingFactory,(void**)&a->wic)))return 0;
    if(analysis_mode==2)return 1;
    if(use_gpu){
        wchar_t *path=malloc(STP_PATH*sizeof(*path));
        if(path&&stp_exe_path(path,L"gpu\\onnxruntime.dll")){
            a->gpu_module=LoadLibraryExW(path,NULL,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
        }free(path);
        if(a->gpu_module){GetOrtBase get=(GetOrtBase)GetProcAddress(a->gpu_module,"OrtGetApiBase");
            const OrtApiBase *base=get?get():NULL;
            if(base&&open_session(a,base->GetApi(ORT_API_VERSION),1))return 1;
        }
        close_session(a);
    }
    if(open_session(a,OrtGetApiBase()->GetApi(ORT_API_VERSION),0))return 1;
    stp_ai_close(a);return 0;
}
void stp_ai_close(StpAI *a) {
    if(a->wic)IWICImagingFactory_Release(a->wic);
    close_session(a);memset(a,0,sizeof(*a));
}
static int infer_once(StpAI *a,const BYTE *rgb,double *score) {
    if(!a->session)return 0;
    float *input=malloc(3*PIXELS*sizeof(float));if(!input)return 0;
    for(size_t i=0;i<PIXELS;i++)for(size_t c=0;c<3;c++)input[c*PIXELS+i]=(float)rgb[i*3+c]/127.5f-1.0f;
    int64_t shape[4]={1,3,SIDE,SIDE}; OrtValue *iv=NULL,*ov=NULL; OrtTensorTypeAndShapeInfo *info=NULL;
    const char *in[]={"pixel_values"},*out[]={"logits"}; float *logits=NULL; size_t count=0; ONNXTensorElementDataType type; int ok=0;
    if(!ortok(a,a->api->CreateTensorWithDataAsOrtValue(a->memory,input,3*PIXELS*sizeof(float),shape,4,ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,&iv)))goto done;
    const OrtValue *inputs[]={iv};
    if(!ortok(a,a->api->Run(a->session,NULL,in,inputs,1,out,1,&ov))||
       !ortok(a,a->api->GetTensorTypeAndShape(ov,&info))||
       !ortok(a,a->api->GetTensorElementType(info,&type))||type!=ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT||
       !ortok(a,a->api->GetTensorShapeElementCount(info,&count))||count!=2||
       !ortok(a,a->api->GetTensorMutableData(ov,(void**)&logits)))goto done;
    *score=stp_nsfw_score(logits[0],logits[1]);ok=*score>=0;
done: if(info)a->api->ReleaseTensorTypeAndShapeInfo(info);if(ov)a->api->ReleaseValue(ov);if(iv)a->api->ReleaseValue(iv);free(input);return ok;
}
static int infer(StpAI *a,const BYTE *rgb,double *score){
    if(infer_once(a,rgb,score))return 1;
    if(!a->gpu_active)return 0;
    close_session(a);
    if(!open_session(a,OrtGetApiBase()->GetApi(ORT_API_VERSION),0)) {close_session(a);return 0;}
    return infer_once(a,rgb,score);
}
static int source_score(StpAI *a,IWICBitmapSource *source,double *score) {
    IWICBitmapScaler *scale=NULL;IWICFormatConverter *conv=NULL;BYTE *rgb=NULL;int ok=0;
    if(FAILED(IWICImagingFactory_CreateBitmapScaler(a->wic,&scale))||FAILED(IWICBitmapScaler_Initialize(scale,source,SIDE,SIDE,WICBitmapInterpolationModeLinear))||
       FAILED(IWICImagingFactory_CreateFormatConverter(a->wic,&conv))||FAILED(IWICFormatConverter_Initialize(conv,(IWICBitmapSource*)scale,&GUID_WICPixelFormat24bppRGB,WICBitmapDitherTypeNone,NULL,0,WICBitmapPaletteTypeCustom)))goto done;
    rgb=malloc(3*PIXELS);if(!rgb||FAILED(IWICFormatConverter_CopyPixels(conv,NULL,SIDE*3,3*PIXELS,rgb)))goto done;
    ok=infer(a,rgb,score)?1:-1;
done:free(rgb);if(conv)IWICFormatConverter_Release(conv);if(scale)IWICBitmapScaler_Release(scale);return ok;
}
int stp_ai_bgra(StpAI *a,const BYTE *bgra,unsigned w,unsigned h,double *score){
    IWICBitmap *bmp=NULL;int ok=0;if(!bgra||!w||!h||w>STP_PREVIEW_SIDE||h>STP_PREVIEW_SIDE)return 0;
    if(SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(a->wic,w,h,&GUID_WICPixelFormat32bppBGRA,w*4,w*h*4,(BYTE*)bgra,&bmp)))ok=source_score(a,(IWICBitmapSource*)bmp,score);
    if(bmp)IWICBitmap_Release(bmp);return ok;
}
static void frame_preview(StpAI *a,IWICBitmapSource *source,unsigned w,unsigned h,unsigned index,unsigned total,StpPixels *pix){
    IWICBitmapScaler *scale=NULL;IWICFormatConverter *conv=NULL;unsigned x=0,y=0;BYTE *buf=NULL;
    if(!stp_fit(w,h,STP_PREVIEW_SIDE,STP_PREVIEW_SIDE,&x,&y))return;
    if(FAILED(IWICImagingFactory_CreateBitmapScaler(a->wic,&scale))||FAILED(IWICBitmapScaler_Initialize(scale,source,x,y,WICBitmapInterpolationModeLinear))||
       FAILED(IWICImagingFactory_CreateFormatConverter(a->wic,&conv))||FAILED(IWICFormatConverter_Initialize(conv,(IWICBitmapSource*)scale,&GUID_WICPixelFormat32bppBGRA,WICBitmapDitherTypeNone,NULL,0,WICBitmapPaletteTypeCustom)))goto done;
    buf=malloc((size_t)x*y*4);if(!buf||FAILED(IWICFormatConverter_CopyPixels(conv,NULL,x*4,x*y*4,buf)))goto done;
    stp_pixels_free(pix);*pix=(StpPixels){x,y,index,total,buf};buf=NULL;
done:free(buf);if(conv)IWICFormatConverter_Release(conv);if(scale)IWICBitmapScaler_Release(scale);
}
int stp_ai_image(StpAI *a,const BYTE *bytes,size_t len,double *score,unsigned *frames,StpPixels *best) {
    IWICStream *stream=NULL;IWICBitmapDecoder *dec=NULL;UINT n=0;int result=0;*score=0;*frames=0;
    if(!len||len>UINT32_MAX||FAILED(IWICImagingFactory_CreateStream(a->wic,&stream))||
       FAILED(IWICStream_InitializeFromMemory(stream,(BYTE*)bytes,(DWORD)len))||
       FAILED(IWICImagingFactory_CreateDecoderFromStream(a->wic,(IStream*)stream,NULL,WICDecodeMetadataCacheOnDemand,&dec))||
       FAILED(IWICBitmapDecoder_GetFrameCount(dec,&n))||!n)goto done;
    UINT take=a->analysis_mode==2?1:n>FRAME_LIMIT?FRAME_LIMIT:n;int partial=n>take;
    for(UINT i=0;i<take;i++){
        UINT idx=take==1?0:(UINT)((uint64_t)i*(n-1)/(take-1));double p=0;UINT w=0,h=0;IWICBitmapFrameDecode *frame=NULL;
        if(FAILED(IWICBitmapDecoder_GetFrame(dec,idx,&frame))||FAILED(IWICBitmapFrameDecode_GetSize(frame,&w,&h))||!w||!h||(uint64_t)w*h>50000000u){if(frame)IWICBitmapFrameDecode_Release(frame);partial=1;continue;}
        if(a->analysis_mode==2){frame_preview(a,(IWICBitmapSource*)frame,w,h,idx+1,n,best);IWICBitmapFrameDecode_Release(frame);result=best->bgra?1:0;goto done;}
        int r=source_score(a,(IWICBitmapSource*)frame,&p);
        if(r<0){IWICBitmapFrameDecode_Release(frame);result=-1;goto done;}
        if(r==0){IWICBitmapFrameDecode_Release(frame);partial=1;continue;}
        if(!*frames||p>*score){*score=p;stp_pixels_free(best);frame_preview(a,(IWICBitmapSource*)frame,w,h,idx+1,n,best);}
        ++*frames;IWICBitmapFrameDecode_Release(frame);
    }
    if(*frames)result=partial?2:1;
done:if(dec)IWICBitmapDecoder_Release(dec);if(stream)IWICStream_Release(stream);
    if(!result&&stp_image_decode_fallback(bytes,len,best)){
        if(a->analysis_mode==2)return 1;
        int r=stp_ai_bgra(a,best->bgra,best->w,best->h,score);if(r==1){*frames=1;return 2;}return r;
    }
    return result;
}
