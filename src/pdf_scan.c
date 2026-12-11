/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pdf_scan.h"
#include <fpdfview.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define PDF_LIMIT 32
int stp_pdf_magic(const BYTE *b,size_t n){return n>=5&&!memcmp(b,"%PDF-",5);}
static int render_page(FPDF_DOCUMENT doc,unsigned idx,unsigned pages,StpPixels *out){
    FPDF_PAGE page=FPDF_LoadPage(doc,(int)idx);if(!page)return 0;
    double pw=FPDF_GetPageWidth(page),ph=FPDF_GetPageHeight(page);
    if(!isfinite(pw)||!isfinite(ph)||pw<=0||ph<=0){FPDF_ClosePage(page);return 0;}
    double scale=STP_PREVIEW_SIDE/(pw>ph?pw:ph);
    unsigned w=(unsigned)fmax(1.0,fmin(STP_PREVIEW_SIDE,pw*scale)),h=(unsigned)fmax(1.0,fmin(STP_PREVIEW_SIDE,ph*scale));
    StpPixels pix={w,h,idx+1,pages,malloc((size_t)w*h*4)};
    if(!pix.bgra){FPDF_ClosePage(page);return 0;}
    FPDF_BITMAP bm=FPDFBitmap_CreateEx((int)w,(int)h,FPDFBitmap_BGRA,pix.bgra,(int)w*4);
    if(!bm){stp_pixels_free(&pix);FPDF_ClosePage(page);return 0;}
    FPDFBitmap_FillRect(bm,0,0,(int)w,(int)h,0xffffffffu);
    FPDF_RenderPageBitmap(bm,page,0,0,(int)w,(int)h,0,FPDF_ANNOT);
    FPDFBitmap_Destroy(bm);FPDF_ClosePage(page);stp_pixels_free(out);*out=pix;return 1;
}
/* PDFium is used by the scan worker, or by the UI only after that worker exits. */
int stp_pdf_render_page(const BYTE *bytes,size_t len,unsigned page,StpPixels *out){
    if(!bytes||!len||!page||!out)return 0;
    FPDF_DOCUMENT doc=FPDF_LoadMemDocument64(bytes,len,NULL);if(!doc)return 0;
    int pages=FPDF_GetPageCount(doc);int ok=pages>0&&page<=(unsigned)pages&&render_page(doc,page-1,(unsigned)pages,out);FPDF_CloseDocument(doc);return ok;
}
int stp_pdf_score(StpAI *ai,const BYTE *bytes,size_t len,double *score,unsigned *frames,StpPixels *best,volatile LONG *cancel){
    *score=0;*frames=0;int result=0,partial=0;
    FPDF_DOCUMENT doc=FPDF_LoadMemDocument64(bytes,len,NULL);if(!doc)return 0;
    int pages=FPDF_GetPageCount(doc);if(pages<=0)goto end;
    if(ai&&ai->analysis_mode==2){result=render_page(doc,0,(unsigned)pages,best);goto end;}
    int take=pages>PDF_LIMIT?PDF_LIMIT:pages;partial=take<pages;
    for(int i=0;i<take;i++){
        if(InterlockedCompareExchange(cancel,0,0)){partial=1;break;}
        int idx=take==1?0:(int)((int64_t)i*(pages-1)/(take-1));
        StpPixels pix={0};if(!render_page(doc,(unsigned)idx,(unsigned)pages,&pix)){partial=1;continue;}
        unsigned w=pix.w,h=pix.h;
        double p=0;int ok=stp_ai_bgra(ai,pix.bgra,w,h,&p);
        if(ok<0){stp_pixels_free(&pix);result=-1;goto end;}
        if(!ok){stp_pixels_free(&pix);partial=1;continue;}
        if(!*frames||p>*score){*score=p;stp_pixels_free(best);*best=pix;memset(&pix,0,sizeof(pix));}
        ++*frames;stp_pixels_free(&pix);
    }
    if(*frames)result=partial?2:1;
end:FPDF_CloseDocument(doc);return result;
}
