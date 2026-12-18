/* SPDX-License-Identifier: MIT */
/* One-rank MPI for HPL. A send or receive would mean a grid larger than 1 x 1, so it aborts. */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
unsigned long long clock_gettime_nsec_np(int);
static int fail(const char *what) { fprintf(stderr, "mpi1: %s needs more than one rank\n", what); exit(2); }
int MPI_Init(int *c, char ***v) { (void)c; (void)v; return 0; }
int MPI_Finalize(void) { return 0; }
int MPI_Abort(MPI_Comm c, int e) { (void)c; exit(e); }
double MPI_Wtime(void) { return clock_gettime_nsec_np(4) / 1e9; }
int MPI_Comm_rank(MPI_Comm c, int *r) { (void)c; *r = 0; return 0; }
int MPI_Comm_size(MPI_Comm c, int *s) { (void)c; *s = 1; return 0; }
int MPI_Comm_split(MPI_Comm c, int color, int key, MPI_Comm *n) { (void)c; (void)key; *n = color == MPI_UNDEFINED ? MPI_COMM_NULL : 2; return 0; }
int MPI_Comm_free(MPI_Comm *c) { *c = MPI_COMM_NULL; return 0; }
int MPI_Comm_dup(MPI_Comm c, MPI_Comm *n) { *n = c; return 0; }
int MPI_Send(void *b, int n, MPI_Datatype t, int d, int g, MPI_Comm c) { (void)b; (void)n; (void)t; (void)d; (void)g; (void)c; return fail("MPI_Send"); }
int MPI_Ssend(void *b, int n, MPI_Datatype t, int d, int g, MPI_Comm c) { return MPI_Send(b, n, t, d, g, c); }
int MPI_Recv(void *b, int n, MPI_Datatype t, int s, int g, MPI_Comm c, MPI_Status *st) { (void)b; (void)n; (void)t; (void)s; (void)g; (void)c; (void)st; return fail("MPI_Recv"); }
int MPI_Isend(void *b, int n, MPI_Datatype t, int d, int g, MPI_Comm c, MPI_Request *r) { (void)r; return MPI_Send(b, n, t, d, g, c); }
int MPI_Issend(void *b, int n, MPI_Datatype t, int d, int g, MPI_Comm c, MPI_Request *r) { (void)r; return MPI_Send(b, n, t, d, g, c); }
int MPI_Irecv(void *b, int n, MPI_Datatype t, int s, int g, MPI_Comm c, MPI_Request *r) { (void)r; return MPI_Recv(b, n, t, s, g, c, 0); }
int MPI_Wait(MPI_Request *r, MPI_Status *s) { (void)r; (void)s; return 0; }
int MPI_Iprobe(int s, int g, MPI_Comm c, int *f, MPI_Status *st) { (void)s; (void)g; (void)c; (void)st; *f = 0; return 0; }
int MPI_Sendrecv(void *a, int b, MPI_Datatype c, int d, int e, void *f, int g, MPI_Datatype h, int i, int j, MPI_Comm k, MPI_Status *l) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; (void)j; (void)k; (void)l; return fail("MPI_Sendrecv"); }
int MPI_Type_contiguous(int n, MPI_Datatype o, MPI_Datatype *t) { (void)n; (void)o; *t = 9; return 0; }
int MPI_Type_vector(int a, int b, int c, MPI_Datatype o, MPI_Datatype *t) { (void)a; (void)b; (void)c; (void)o; *t = 9; return 0; }
int MPI_Type_create_struct(int n, int *l, MPI_Aint *d, MPI_Datatype *o, MPI_Datatype *t) { (void)n; (void)l; (void)d; (void)o; *t = 9; return 0; }
int MPI_Type_struct(int n, int *l, MPI_Aint *d, MPI_Datatype *o, MPI_Datatype *t) { return MPI_Type_create_struct(n, l, d, o, t); }
int MPI_Type_commit(MPI_Datatype *t) { (void)t; return 0; }
int MPI_Type_free(MPI_Datatype *t) { *t = MPI_DATATYPE_NULL; return 0; }
int MPI_Get_address(void *p, MPI_Aint *a) { *a = (MPI_Aint)p; return 0; }
int MPI_Address(void *p, MPI_Aint *a) { return MPI_Get_address(p, a); }
