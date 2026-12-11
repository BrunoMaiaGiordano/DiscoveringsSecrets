/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "core.h"
#include <math.h>
#include <string.h>
double stp_nsfw_score(float normal, float nsfw) {
    if (!isfinite(normal) || !isfinite(nsfw)) return -1.0;
    double d = (double)normal - (double)nsfw;
    if (d >= 0) { double e = exp(-d); return e / (1.0 + e); }
    return 1.0 / (1.0 + exp(d));
}
size_t stp_csv_field(const char *in, char *out, size_t cap) {
    size_t n = 0;
    const char *p = in;
    if (!in || !out || cap < 3) return 0;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    int prefix = (*p && strchr("=+-@", *p) != NULL) || *in == '\t' || *in == '\r' || *in == '\n';
    out[n++] = '"';
    if (prefix) { if (n >= cap-1) return 0; out[n++] = '\''; }
    for (; *in; ++in) {
        if (n >= cap-2) return 0;
        if (*in == '"') { if (n >= cap-3) return 0; out[n++] = '"'; }
        out[n++] = *in;
    }
    if (n >= cap-1) return 0;
    out[n++] = '"'; out[n] = 0;
    return n;
}
int stp_archive_budget(size_t used, size_t next, size_t limit) {
    return used <= limit && next <= limit - used;
}

int stp_review_match(double score,double threshold,int type,int ai_filter,int type_filter){
    if(type_filter&&type!=type_filter)return 0;
    int known=isfinite(score)&&score>=0&&score<=1;
    if(ai_filter==1)return known&&score>=threshold;
    if(ai_filter==2)return known&&score<threshold;
    if(ai_filter==3)return !known;
    return 1;
}
