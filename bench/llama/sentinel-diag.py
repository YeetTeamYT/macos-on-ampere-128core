#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Run in a llama.cpp checkout (3e09b63): test-backend-ops then prints which bytes of a sentinel differ, and what a second read gives.
p='tests/test-backend-ops/common.cpp'; s=open(p).read()
a='                printf("sentinel mismatch: %s ", t1->name);\n'; assert s.count(a)==1
s=s.replace(a,'''                printf("sentinel mismatch: %s ", t1->name);
                    {
                        const size_t n = ggml_nbytes(t1);
                        size_t bad = 0, first = n, last = 0, lines = 0, ll = n;
                        for (size_t i = 0; i < n; i++) if (t1_data[i] != t2_data[i]) { if (first == n) first = i; last = i; bad++; if (i / 64 != ll) { ll = i / 64; lines++; } }
                        std::vector<uint8_t> again(n);
                        ggml_backend_tensor_get(t1, again.data(), 0, n);
                        size_t z = 0;
                        for (size_t i = 0; i < n; i++) z += t1_data[i] != t2_data[i] && t1_data[i] == 0;
                        fprintf(stderr, "SENT %s: %zu bytes in %zu lines, +%zu..+%zu, %zu zero; read again: %s; backend %08x copy %08x again %08x\\n", t1->name, bad, lines, first, last, z,
                                memcmp(again.data(), t2_data.data(), n) == 0 ? "right" : memcmp(again.data(), t1_data.data(), n) == 0 ? "same wrong" : "differs again",
                                *(uint32_t *) &t1_data[first & ~3], *(uint32_t *) &t2_data[first & ~3], *(uint32_t *) &again[first & ~3]);
                    }
''',1)
open(p,'w').write(s)
