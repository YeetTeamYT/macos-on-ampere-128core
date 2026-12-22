// SPDX-License-Identifier: GPL-3.0-or-later
// one flash attention on Metal and the CPU, with simple inputs
#include "ggml.h"
#include "ggml-backend.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <cmath>
#include <functional>
typedef std::function<float(int,int)> F;
static std::vector<float> run(ggml_backend_t be, int dk, int nq, int kv, F fq, F fk, F fv, F fm = nullptr) {
    ggml_init_params p = { 1<<20, nullptr, true };
    ggml_context *c = ggml_init(p);
    ggml_tensor *q = ggml_new_tensor_4d(c, GGML_TYPE_F32, dk, nq, 1, 1), *k = ggml_new_tensor_4d(c, GGML_TYPE_F16, dk, kv, 1, 1), *v = ggml_new_tensor_4d(c, GGML_TYPE_F16, dk, kv, 1, 1);
    ggml_tensor *m = fm ? ggml_new_tensor_4d(c, GGML_TYPE_F16, kv, nq, 1, 1) : nullptr;
    ggml_tensor *o = ggml_flash_attn_ext(c, q, k, v, m, 1.0f/sqrtf(dk), 0.0f, 0.0f);
    ggml_cgraph *g = ggml_new_graph(c); ggml_build_forward_expand(g, o);
    ggml_backend_buffer_t b = ggml_backend_alloc_ctx_tensors(c, be);
    std::vector<float> t(dk*nq); for (int j=0;j<nq;j++) for (int i=0;i<dk;i++) t[j*dk+i]=fq(i,j);
    ggml_backend_tensor_set(q, t.data(), 0, ggml_nbytes(q));
    for (int w=0; w<2; w++) { std::vector<ggml_fp16_t> h(dk*kv); for (int j=0;j<kv;j++) for (int i=0;i<dk;i++) h[j*dk+i]=ggml_fp32_to_fp16((w?fv:fk)(i,j));
        ggml_backend_tensor_set(w?v:k, h.data(), 0, h.size()*2); }
    if (m) { std::vector<ggml_fp16_t> h(kv*nq); for (int j=0;j<nq;j++) for (int i=0;i<kv;i++) h[j*kv+i]=ggml_fp32_to_fp16(fm(i,j)); ggml_backend_tensor_set(m, h.data(), 0, h.size()*2); }
    ggml_backend_graph_compute(be, g);
    std::vector<float> r(ggml_nelements(o)); ggml_backend_tensor_get(o, r.data(), 0, ggml_nbytes(o));
    ggml_backend_buffer_free(b); ggml_free(c); return r;
}
int main() {
    ggml_backend_load_all();
    ggml_backend_t gpu = nullptr, cpu = ggml_backend_init_by_type(GGML_BACKEND_DEVICE_TYPE_CPU, nullptr);
    for (size_t i=0;i<ggml_backend_dev_count();i++) if (!strncmp(ggml_backend_dev_name(ggml_backend_dev_get(i)),"MTL",3)) gpu = ggml_backend_dev_init(ggml_backend_dev_get(i), nullptr);
    if (!gpu) { puts("no metal"); return 1; }
    const int dk=64, nq=32, kv=64;
    F zero=[](int,int){return 0.f;}, one=[](int,int){return 1.f;}, col=[](int i,int){return (float)i;}, row=[](int,int j){return (float)j;};
    F id=[](int i,int j){return i==j%64?40.f:0.f;};
    F causal=[](int i,int j){return i<=j?0.f:-INFINITY;}, open=[](int,int){return 0.f;}, half=[](int i,int){return i<64?0.f:-INFINITY;}, late=[](int i,int){return i>=64?0.f:-INFINITY;};
    F rnd=[](int i,int j){return (float)((i*37+j*101)%17)/8.f-1.f;};
    struct { const char *n; int nq, kv; F m; } T[] = {{"no mask",57,256,nullptr},{"mask all 0",57,256,open},{"first 64 visible",57,256,half},{"64 and later visible",57,256,late},{"causal kv 256",57,256,causal},{"causal kv 57",57,57,causal},{"causal kv 64 nq 32",32,64,causal},{"causal nq 57 kv 512",57,512,causal}};
    for (auto &t : T) { auto a=run(gpu,dk,t.nq,t.kv,rnd,rnd,row,t.m), b=run(cpu,dk,t.nq,t.kv,rnd,rnd,row,t.m); double e=0; int bad=0, first=-1; for (size_t i=0;i<a.size();i++) { double d=fabs(a[i]-b[i]); if (!(d<0.02)) { bad++; if (first<0) first=i/dk; } if (!(d<=e)) e=d; }
        printf("%s: max diff %g, %d of %zu wrong, first in query %d (gpu %g cpu %g)\n", t.n, e, bad, a.size(), first, first<0?0.:a[first*dk], first<0?0.:b[first*dk]); }
}
