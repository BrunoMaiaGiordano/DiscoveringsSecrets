/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "carve.h"
#include "image_formats.h"
#include <stdlib.h>
#include <string.h>
#define WINDOW (16u*1024u*1024u)
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#define STP_SIMD 1
#endif
#define LIMIT (64u*1024u*1024u)
#define INVALID SIZE_MAX
static uint32_t le32(const unsigned char *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint32_t be32(const unsigned char *p){return (uint32_t)p[3]|(uint32_t)p[2]<<8|(uint32_t)p[1]<<16|(uint32_t)p[0]<<24;}
static unsigned le16(const unsigned char *p){return p[0]|(unsigned)p[1]<<8;}
static uint64_t le64(const unsigned char *p){return le32(p)|((uint64_t)le32(p+4)<<32);}
enum Kind {NONE,JPEG,PNG,WEBP,BMP,ZIP,SEVEN,AVI,GIF,ICO,PDF,BMFF,EBML,JP2,JXL};
static enum Kind kind(const unsigned char *p,size_t n,int archives){
    if(!n)return NONE;
    /* First-byte dispatch: BMFF's bounded box length always starts with 0.
       Keep every original signature and its structural checks. */
    switch(p[0]){
    case 0:
        if(n>=16&&p[1]<=16&&!memcmp(p+4,"ftyp",4)&&be32(p)>=16&&be32(p)<=1048576&&!(be32(p)%4))return BMFF;
        if(n>=12&&!memcmp(p,"\0\0\0\x0c" "jP  \r\n\x87\n",12))return JP2;
        if(n>=12&&!memcmp(p,"\0\0\0\x0c" "JXL \r\n\x87\n",12))return JXL;
        if(n>=22&&p[1]==0&&p[2]==1&&p[3]==0&&le16(p+4)&&le16(p+4)<=256&&p[9]==0&&le32(p+14)&&le32(p+18)>=6u+16u*le16(p+4)&&le32(p+18)<LIMIT)return ICO;
        break;
    case 0x1a: if(n>=4&&!memcmp(p,"\x1a\x45\xdf\xa3",4))return EBML;break;
    case '%': if(n>=8&&!memcmp(p,"%PDF-",5)&&(p[5]=='1'||p[5]=='2')&&p[6]=='.'&&p[7]>='0'&&p[7]<='9')return PDF;break;
    case 255: if(n>=3&&p[1]==216&&p[2]==255)return JPEG;break;
    case 137: if(n>=8&&!memcmp(p+1,"PNG\r\n\x1a\n",7))return PNG;break;
    case 'R': if(n>=12&&!memcmp(p,"RIFF",4)){if(!memcmp(p+8,"WEBP",4))return WEBP;if(!memcmp(p+8,"AVI ",4))return AVI;}break;
    case 'G': if(n>=13&&(!memcmp(p,"GIF87a",6)||!memcmp(p,"GIF89a",6))&&le16(p+6)&&le16(p+8))return GIF;break;
    case 'B': if(n>=18&&p[1]=='M'&&le32(p+6)==0&&le32(p+10)>=26&&le32(p+10)<le32(p+2)&&(le32(p+14)==12||le32(p+14)==40||le32(p+14)==108||le32(p+14)==124))return BMP;break;
    case 'P': if(archives&&n>=4&&!memcmp(p,"PK\003\004",4))return ZIP;break;
    case '7': if(archives&&n>=6&&!memcmp(p,"7z\xbc\xaf\x27\x1c",6))return SEVEN;break;
    default:break;
    }
    return NONE;
}
/* SIMD prefilter only rejects positions that cannot match kind(). It never
   establishes a hit; all surviving positions run the original grammar. */
static size_t next_possible(const unsigned char *p,size_t i,size_t limit,size_t total,int archives){
#ifdef STP_SIMD
    while(limit-i>=16&&total-i>=20){
        __m128i a=_mm_loadu_si128((const __m128i*)(p+i)),b=_mm_loadu_si128((const __m128i*)(p+i+1));
        if(_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_or_si128(a,b),_mm_setzero_si128()))==65535){
            /* All first/second bytes zero; trailing bytes could form ICO/BMFF/JP2/JXL. */
            if(p[i+17]==0&&p[i+18]==0&&p[i+19]==0){i+=16;continue;}
        }
        __m128i c=_mm_loadu_si128((const __m128i*)(p+i+2)),d=_mm_loadu_si128((const __m128i*)(p+i+3)),e=_mm_loadu_si128((const __m128i*)(p+i+4));
#define EQ(v,k) _mm_cmpeq_epi8(v,_mm_set1_epi8((char)(k)))
#define PAIR(x,y) _mm_and_si128(EQ(a,x),EQ(b,y))
#define ADD(x) mask=_mm_or_si128(mask,(x))
        __m128i mask=PAIR(255,216);
        ADD(PAIR(137,'P'));ADD(PAIR('R','I'));ADD(PAIR('G','I'));ADD(PAIR('B','M'));ADD(PAIR(0x1a,0x45));ADD(PAIR('%','P'));
        if(archives){ADD(PAIR('P','K'));ADD(PAIR('7','z'));}
        ADD(_mm_and_si128(EQ(a,0),EQ(e,'f'))); /* BMFF */
        ADD(_mm_and_si128(PAIR(0,0),_mm_or_si128(_mm_and_si128(EQ(c,0),EQ(d,12)),_mm_and_si128(EQ(c,1),EQ(d,0))))); /* JP2/JXL/ICO */
        unsigned bits=(unsigned)_mm_movemask_epi8(mask);
#undef ADD
#undef PAIR
#undef EQ
        if(bits){unsigned k=0;while(!(bits&1u)){bits>>=1;++k;}return i+k;}
        i+=16;
    }
#endif
    while(i<limit&&kind(p+i,total-i,archives)==NONE)++i;
    return i;
}
/* Structural length checks; decoders still validate media. No claim of original-file identity. */
static size_t jpeg(const unsigned char *p,size_t n){
    size_t i=2;int entropy=0,sos=0;
    while(i<n){
        if(entropy){while(i<n&&p[i]!=255)++i;if(i==n)return 0;}
        else if(p[i]!=255)return INVALID;
        while(i<n&&p[i]==255)++i;
        if(i==n)return 0;
        unsigned m=p[i++];
        if(entropy&&(m==0||(m>=0xd0&&m<=0xd7)))continue;
        entropy=0;
        if(m==0xd9)return sos?i:INVALID;
        if(m==0xd8||m==0||(m>=0xd0&&m<=0xd7))return INVALID;
        if(m==1)continue;
        if(n-i<2)return 0;
        size_t z=(size_t)p[i]*256+p[i+1];if(z<2)return INVALID;if(z>n-i)return 0;
        i+=z;if(m==0xda){entropy=1;sos=1;}
    }return 0;
}
/* GIF block grammar: stop at trailer, not a byte inside compressed data. */
static size_t gif_extent(const unsigned char *p,size_t n){
    if(n<13)return 0;size_t i=13;int image=0;
    if(p[10]&128)i+=3u*(2u<<(p[10]&7));if(i>n)return 0;
    while(i<n){unsigned tag=p[i++];if(tag==0x3b)return image?i:INVALID;
        if(tag==0x2c){if(n-i<9)return 0;if(!le16(p+i+4)||!le16(p+i+6))return INVALID;unsigned flags=p[i+8];i+=9;if(flags&128)i+=3u*(2u<<(flags&7));if(i>=n)return 0;unsigned lzw=p[i++];if(lzw<2||lzw>8)return INVALID;image=1;}
        else if(tag==0x21){if(i==n)return 0;++i;}else return INVALID;
        for(;;){if(i==n)return 0;unsigned z=p[i++];if(!z)break;if(z>n-i)return 0;i+=z;}
    }return 0;
}
static size_t ico_extent(const unsigned char *p,size_t n){
    if(n<6)return 0;unsigned count=le16(p+4);if(!count||count>256)return INVALID;size_t table=6u+16u*count,end=table;if(n<table)return 0;
    for(unsigned i=0;i<count;i++){const unsigned char *e=p+6+16*i;uint32_t len=le32(e+8),off=le32(e+12);if(e[3]||!len||off<table||off>LIMIT||len>LIMIT-off)return INVALID;size_t z=(size_t)off+len;if(z>end)end=z;if(z<=n&&!(len>=8&&!memcmp(p+off,"\x89PNG\r\n\x1a\n",8))&&!(len>=4&&(le32(p+off)==12||le32(p+off)==40||le32(p+off)==108||le32(p+off)==124)))return INVALID;}
    return end<=n?end:0;
}
/* A bounded contiguous PDF candidate. Require startxref immediately before
   EOF and an in-range xref table or indirect object (xref stream). The first
   structurally valid revision is returned; later revisions may exist. */
static int pdf_space(unsigned char c){return c==0||c==9||c==10||c==12||c==13||c==32;}
static int pdf_digit(unsigned char c){return c>='0'&&c<='9';}
static int pdf_xref(const unsigned char *p,size_t n,size_t off){
    if(off>=n)return 0;
    size_t i=off;
    if(n-i>=5&&!memcmp(p+i,"xref",4)&&pdf_space(p[i+4]))return 1;
    /* Xref stream starts at an indirect object header. Require /Type /XRef
       in its dictionary before the stream payload (bounded search). */
    if(!pdf_digit(p[i]))return 0;
    while(i<n&&pdf_digit(p[i]))++i;
    if(i==n||!pdf_space(p[i]))return 0;
    while(i<n&&pdf_space(p[i]))++i;
    size_t j=i;while(i<n&&pdf_digit(p[i]))++i;
    if(i==j||i==n||!pdf_space(p[i]))return 0;
    while(i<n&&pdf_space(p[i]))++i;
    if(n-i<4||memcmp(p+i,"obj",3)||!pdf_space(p[i+3]))return 0;
    size_t end=n-i>65536?i+65536:n;
    for(;i+5<=end;++i){
        if(end-i>=6&&!memcmp(p+i,"stream",6))return 0;
        if(!memcmp(p+i,"/Type",5)){j=i+5;while(j<end&&pdf_space(p[j]))++j;
            if(end-j>=5&&!memcmp(p+j,"/XRef",5))return 1;}
    }
    return 0;
}
static size_t pdf_extent(const unsigned char *p,size_t n){
    for(size_t i=8;i+5<=n;++i){
        if(p[i]!='%'||memcmp(p+i,"%%EOF",5)||(p[i-1]!='\r'&&p[i-1]!='\n'))continue;
        size_t j=i;while(j>8&&pdf_space(p[j-1]))--j;
        size_t digits_end=j;while(j>8&&pdf_digit(p[j-1]))--j;
        if(j==digits_end)continue;
        size_t digits_start=j;while(j>8&&pdf_space(p[j-1]))--j;
        if(j<9||memcmp(p+j-9,"startxref",9))continue;
        size_t x=0;int valid=1;
        for(size_t k=digits_start;k<digits_end;++k){unsigned d=p[k]-'0';if(x>(SIZE_MAX-d)/10){valid=0;break;}x=x*10+d;}
        if(!valid||x>=j-9||!pdf_xref(p,j-9,x))continue;
        size_t end=i+5;
        if(end==n)return end;
        if(p[end]=='\r')++end;
        if(end<n&&p[end]=='\n')++end;
        return end;
    }
    return 0;
}
static size_t extent(enum Kind k,const unsigned char *p,size_t n){
    if(k==JPEG)return jpeg(p,n);
    if(k==PDF)return pdf_extent(p,n);
    if(k==GIF)return gif_extent(p,n);
    if(k==ICO)return ico_extent(p,n);
    if(k==PNG){size_t i=8;int first=1,idat=0;while(n-i>=12){uint32_t z=be32(p+i);if(z>LIMIT-12)return INVALID;if(first&&(z!=13||memcmp(p+i+4,"IHDR",4)))return INVALID;first=0;if((size_t)z>n-i-12)return 0;if(!memcmp(p+i+4,"IDAT",4))idat=1;if(!memcmp(p+i+4,"IEND",4))return z==0&&idat?i+12:INVALID;i+=(size_t)z+12;}return 0;}
    if(k==WEBP||k==BMP||k==AVI){if(n<18)return 0;uint64_t z=(k==WEBP||k==AVI)?(uint64_t)le32(p+4)+8:le32(p+2);if(z<18||z>LIMIT)return INVALID;return z<=n?(size_t)z:0;}
    if(k==SEVEN){if(n<32)return 0;uint64_t off=le64(p+12),sz=le64(p+20);if(off>LIMIT-32||sz>LIMIT-32-off)return INVALID;size_t z=(size_t)(32+off+sz);return z<=n?z:0;}
    if(k==ZIP){if(n<30)return 0;for(size_t i=30;i+22<=n;i++)if(p[i]=='P'&&!memcmp(p+i,"PK\005\006",4)){unsigned entries=le16(p+i+10);uint32_t sz=le32(p+i+12),off=le32(p+i+16);size_t end=i+22u+le16(p+i+20);if(le16(p+i+4)||le16(p+i+6)||!entries||entries==65535||le16(p+i+8)!=entries||off>i||sz!=i-off||sz<46||memcmp(p+off,"PK\001\002",4))continue;return end<=n?end:0;}return 0;}
    return INVALID;
}
static const char *suffix(enum Kind k){static const char *s[]={"unknown","jpg","png","webp","bmp","zip","7z","avi","gif","ico","pdf"};return s[k];}
static uint64_t be64(const unsigned char *p){return ((uint64_t)be32(p)<<32)|be32(p+4);}
static int box_is(const unsigned char *t,const char *s){return !memcmp(t,s,4);}
/* Boundaries of finite-size containers are inferred from declared structures,
   not a claim of original EOF or fragment reconstruction. No size==0 boxes. */
static uint64_t box_extent(enum Kind k,uint64_t at,uint64_t remain,StpReadAt read,void *ctx,const char **ext){
    unsigned char h[512];size_t hn=remain<sizeof(h)?(size_t)remain:sizeof(h);
    if(hn<16||!read(ctx,at,h,hn))return 0;
    const char *image=k==BMFF?stp_image_format(h,hn):NULL;int movie=k==BMFF&&!image;
    if(movie){const unsigned char *b=h+8;if(!(box_is(b,"isom")||box_is(b,"mp41")||box_is(b,"mp42")||box_is(b,"iso2")||box_is(b,"iso5")||box_is(b,"iso6")||box_is(b,"qt  ")||box_is(b,"M4V ")||!memcmp(b,"3gp",3)))return 0;}
    *ext=k==JP2?"jp2":k==JXL?"jxl":image?image:box_is(h+8,"qt  ")?"mov":"mp4";
    uint64_t pos=0,last=0;int index=0,data=0;
    for(unsigned i=0;i<4096&&remain-pos>=8;i++){
        size_t n=remain-pos>=16?16:8;if(!read(ctx,at+pos,h,n))break;
        uint64_t z=be32(h);unsigned header=8;if(z==1){if(n<16)break;z=be64(h+8);header=16;}
        if(z<header||z>remain-pos)break;const unsigned char *t=h+4;
        int known=0;
        if(k==BMFF){known=box_is(t,"ftyp")||box_is(t,"moov")||box_is(t,"mdat")||box_is(t,"meta")||box_is(t,"free")||box_is(t,"skip")||box_is(t,"wide")||box_is(t,"uuid")||box_is(t,"moof")||box_is(t,"sidx")||box_is(t,"mfra")||box_is(t,"pdin")||box_is(t,"styp");if(i&&box_is(t,"ftyp"))break;if(box_is(t,"moov")||(!movie&&box_is(t,"meta")))index=1;if(box_is(t,"mdat"))data=1;}
        else if(k==JP2){known=box_is(t,"jP  ")||box_is(t,"ftyp")||box_is(t,"jp2h")||box_is(t,"jp2c")||box_is(t,"xml ")||box_is(t,"uuid")||box_is(t,"uinf");if(i&&box_is(t,"jP  "))break;if(box_is(t,"jp2h"))index=1;if(box_is(t,"jp2c"))data=1;}
        else {known=box_is(t,"JXL ")||box_is(t,"ftyp")||box_is(t,"jxlc")||box_is(t,"jxlp")||box_is(t,"Exif")||box_is(t,"xml ")||box_is(t,"brob")||box_is(t,"jumb")||box_is(t,"jxll");if(i&&box_is(t,"JXL "))break;if(box_is(t,"ftyp"))index=1;if(box_is(t,"jxlc"))data=1;/* partial codestream boxes need last-chunk validation: not accepted */}
        if(!known)break;pos+=z;if(index&&data)last=pos;
    }
    return last;
}
static int ebml_size(const unsigned char *p,size_t n,uint64_t *v,unsigned *width){
    if(!n||!p[0])return 0;unsigned w=1,mask=128;while(!(p[0]&mask)){mask>>=1;++w;}if(w>8||w>n)return 0;uint64_t x=p[0]&(mask-1);for(unsigned i=1;i<w;i++)x=(x<<8)|p[i];if(x==((UINT64_C(1)<<(7*w))-1))return 0;*v=x;*width=w;return 1;
}
static uint64_t ebml_extent(uint64_t at,uint64_t remain,StpReadAt read,void *ctx,const char **ext){
    unsigned char h[4096];size_t n=remain<sizeof(h)?(size_t)remain:sizeof(h);uint64_t z;unsigned w;if(n<12||!read(ctx,at,h,n)||!ebml_size(h+4,n-4,&z,&w)||z>n-4-w)return 0;
    size_t end=4+w+(size_t)z;int type=0;
    for(size_t i=4+w;i+3<=end;i++)if(h[i]==0x42&&h[i+1]==0x82){uint64_t l;unsigned m;if(ebml_size(h+i+2,end-i-2,&l,&m)&&l<=end-i-2-m){const unsigned char *s=h+i+2+m;if(l==8&&!memcmp(s,"matroska",8))type=1;else if(l==4&&!memcmp(s,"webm",4))type=2;}}
    if(!type||end+5>n||memcmp(h+end,"\x18\x53\x80\x67",4)||!ebml_size(h+end+4,n-end-4,&z,&w)||!z||z>remain-end-4-w)return 0;
    *ext=type==2?"webm":"mkv";return end+4+w+z;
}
int stp_carve_range_resilient(uint64_t start,uint64_t length,int archives,StpReadAt read_at,StpCarved found,StpCarvedRange stream,StpStop stop,void *ctx,StpCarveProgress progress,StpCarveGap gap){
    if(!read_at||!found||length>UINT64_MAX-start)return 0;
    unsigned char *window=malloc(WINDOW+22),*candidate=NULL;int rc=1;
    if(!window)return 0;
    uint64_t at=0;
    while(at<length){
        if(stop&&stop(ctx)){rc=2;break;}
        uint64_t remain=length-at;size_t main=remain>WINDOW?WINDOW:(size_t)remain;
        size_t total=remain>main+22?main+22:(size_t)remain;
        while(!read_at(ctx,start+at,window,total)){
            uint64_t bad=0,end=0,absolute=start+at;
            if(!gap||!gap(ctx,&bad,&end)||end<=absolute||bad>=absolute+total||end<=bad){rc=0;goto done;}
            if(bad<=absolute){at=end-start;if(at>length)at=length;goto next_window;}
            total=(size_t)(bad-absolute);if(main>total)main=total;
        }
        size_t i=0,next_poll=0;
        while(i<main){
            if(i>=next_poll){next_poll=i+4096;if(stop&&stop(ctx)){rc=2;goto done;}}
            size_t search_end=next_poll<main?next_poll:main;
            i=next_possible(window,i,search_end,total,archives);
            if(i==search_end)continue;
            enum Kind k=kind(window+i,total-i,archives);if(k==NONE){++i;continue;}
            if(progress)progress(ctx,at+i,length); /* before potentially long validation */
            const char *ext=NULL;uint64_t span=0;
            if(k==BMFF||k==JP2||k==JXL)span=box_extent(k,start+at+i,remain-i,read_at,ctx,&ext);
            else if(k==EBML)span=ebml_extent(start+at+i,remain-i,read_at,ctx,&ext);
            else if(k==AVI||k==WEBP||k==BMP){uint64_t z=k==BMP?le32(window+i+2):(uint64_t)le32(window+i+4)+8;if(z>LIMIT&&z<=remain-i){span=z;ext=suffix(k);}}
            if(span){
                int ok=0;if(stream)ok=stream(ctx,start+at+i,span,ext);
                else if(span<=LIMIT){unsigned char *next=realloc(candidate,(size_t)span);if(!next){rc=0;goto done;}candidate=next;if(!read_at(ctx,start+at+i,candidate,(size_t)span)){rc=0;goto done;}ok=found(ctx,start+at+i,candidate,(size_t)span,ext);}
                else {++i;continue;}
                if(!ok){rc=2;goto done;}if(ok==2){++i;continue;}if(span>main-i){at+=i+span;goto next_window;}i+=(size_t)span;continue;
            }
            if(k==BMFF||k==EBML||k==JP2||k==JXL){++i;continue;}
            size_t cap=remain-i>LIMIT?LIMIT:(size_t)(remain-i),want=cap>4096?4096:cap,have=0,z=0;
            while(want){
                if(stop&&stop(ctx)){rc=2;goto done;}
                unsigned char *next=realloc(candidate,want);if(!next){rc=0;goto done;}candidate=next;
                size_t cached=0;
                if(i+have<total){cached=total-i-have;if(cached>want-have)cached=want-have;memcpy(candidate+have,window+i+have,cached);}
                if(cached<want-have&&!read_at(ctx,start+at+i+have+cached,candidate+have+cached,want-have-cached)){
                    uint64_t bad,end,base=start+at+i;
                    if(!gap||!gap(ctx,&bad,&end)){rc=0;goto done;}
                    /* Validate a complete object before the gap, without borrowing bytes across it. */
                    if(bad>base+have&&bad<base+want){size_t prefix=(size_t)(bad-base);if(read_at(ctx,base+have,candidate+have,prefix-have)){have=prefix;z=extent(k,candidate,have);break;}}
                    z=INVALID;break;
                }have=want;
                z=extent(k,candidate,have);
                /* At a buffer edge allow PDF EOF's optional CR/LF to arrive. */
                if(k==PDF&&z&&z!=INVALID&&z==have&&have<cap){want=have+((cap-have)>=2?2:1);continue;}
                if(z||have==cap)break;want=have>cap/2?cap:have*2;
            }
            if(z&&z!=INVALID){if(!found(ctx,start+at+i,candidate,z,suffix(k))){rc=2;goto done;}if(z>main-i){at+=i+z;goto next_window;}i+=z;}
            else ++i;
        }
        at+=main;
next_window: if(progress)progress(ctx,at,length);
    }
done:free(candidate);free(window);return rc;
}

int stp_carve_range_stream(uint64_t start,uint64_t length,int archives,StpReadAt read_at,StpCarved found,StpCarvedRange stream,StpStop stop,void *ctx,StpCarveProgress progress){return stp_carve_range_resilient(start,length,archives,read_at,found,stream,stop,ctx,progress,NULL);}

int stp_carve_range_progress(uint64_t start,uint64_t length,int archives,StpReadAt read_at,StpCarved found,StpStop stop,void *ctx,StpCarveProgress progress){return stp_carve_range_stream(start,length,archives,read_at,found,NULL,stop,ctx,progress);}
int stp_carve_range(uint64_t start,uint64_t length,int archives,StpReadAt read_at,StpCarved found,StpStop stop,void *ctx){return stp_carve_range_progress(start,length,archives,read_at,found,stop,ctx,NULL);}
