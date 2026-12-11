/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "core.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1; } } while(0)
int main(void){
    CHECK(fabs(stp_nsfw_score(0,0)-0.5)<1e-12);
    CHECK(stp_nsfw_score(1000,-1000)==0);
    CHECK(stp_nsfw_score(-1000,1000)==1);
    CHECK(stp_nsfw_score(NAN,0)<0);
    char b[128];
    CHECK(stp_csv_field("a,b\"c",b,sizeof(b))&&strcmp(b,"\"a,b\"\"c\"")==0);
    CHECK(stp_csv_field(" =1+2",b,sizeof(b))&&strcmp(b,"\"' =1+2\"")==0);
    CHECK(stp_csv_field("",b,3)==2);
    CHECK(stp_csv_field("abc",b,3)==0);
    CHECK(stp_archive_budget(8,2,10));
    CHECK(!stp_archive_budget(8,3,10));
    CHECK(!stp_archive_budget((size_t)-1,2,10));
    puts("PASS: score, CSV escaping, archive limits");return 0;
}
