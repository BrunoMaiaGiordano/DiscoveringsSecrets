/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Neutral PDF rendering test. Stub inference only; not an AI validation. */
#include "pdf_scan.h"
#include <fpdfview.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
int stp_ai_bgra(StpAI *ai,const BYTE *b,unsigned w,unsigned h,double *score){(void)ai;assert(b&&w&&h);*score=0.25;return 1;}
int main(void){
    char pdf[4096];size_t n=0,off[5]={0};
    const char *obj[]={"<< /Type /Catalog /Pages 2 0 R >>","<< /Type /Pages /Kids [3 0 R] /Count 1 >>","<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 100] /Resources << >> /Contents 4 0 R >>","<< /Length 25 >>\nstream\n0 0 1 rg 0 0 200 100 re f\nendstream"};
    n+=(size_t)snprintf(pdf+n,sizeof(pdf)-n,"%%PDF-1.4\n");
    for(int i=1;i<=4;i++){off[i]=n;n+=(size_t)snprintf(pdf+n,sizeof(pdf)-n,"%d 0 obj\n%s\nendobj\n",i,obj[i-1]);}
    size_t xref=n;n+=(size_t)snprintf(pdf+n,sizeof(pdf)-n,"xref\n0 5\n0000000000 65535 f \n");
    for(int i=1;i<=4;i++)n+=(size_t)snprintf(pdf+n,sizeof(pdf)-n,"%010llu 00000 n \n",(unsigned long long)off[i]);
    n+=(size_t)snprintf(pdf+n,sizeof(pdf)-n,"trailer\n<< /Size 5 /Root 1 0 R >>\nstartxref\n%llu\n%%%%EOF\n",(unsigned long long)xref);
    FPDF_InitLibrary();StpPixels p={0};assert(stp_pdf_magic((BYTE*)pdf,n));assert(stp_pdf_render_page((BYTE*)pdf,n,1,&p));assert(p.w==640&&p.h==320&&p.index==1&&p.total==1);size_t j=((size_t)(p.h/2)*p.w+p.w/2)*4;assert(p.bgra[j]>200&&p.bgra[j+1]<50&&p.bgra[j+2]<50);assert(!stp_pdf_render_page((BYTE*)pdf,n,2,&p));stp_pixels_free(&p);
    double score=0;unsigned frames=0;volatile LONG cancel=0;assert(stp_pdf_score(NULL,(BYTE*)pdf,n,&score,&frames,&p,&cancel)==1&&frames==1&&score==0.25);stp_pixels_free(&p);FPDF_DestroyLibrary();return 0;
}
