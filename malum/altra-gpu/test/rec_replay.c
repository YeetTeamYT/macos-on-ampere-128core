// SPDX-License-Identifier: MIT
/* rec_replay: feeds a recording of the plug-in's commands to a running malum_gpud, like replay_rec.py with INJECT=0
 * and no frames kept, for machines without Python (macOS). Run the daemon with MALUM_GPU_DUMP=N:DIR to compare its
 * textures with another renderer's (test/cmptex.py).
 * usage: rec_replay RECORDING FIFO_PREFIX [WARM_SECONDS]   e.g. rec_replay rec.bin /private/tmp/malum-gpu 45 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int req, rep;

static int send_all(const void *p, size_t n)
{
   for (const uint8_t *b = p; n;) {
      const long w = write(req, b, n);
      if (w < 0 && errno == EAGAIN) { /* a blocked FIFO writer here can miss its wakeup for good: wait a little, retry */
         struct pollfd pf = {.fd = req, .events = POLLOUT};
         poll(&pf, 1, 20);
         continue;
      }
      if (w <= 0)
         return -1;
      b += w, n -= (size_t)w;
   }
   return 0;
}

static int reply(void)
{
   uint8_t b[48];
   for (size_t got = 0; got < sizeof b;) {
      const long r = read(rep, b + got, sizeof b - got);
      if (r <= 0)
         return -1;
      got += (size_t)r;
   }
   return 0;
}

int main(int argc, char **argv)
{
   if (argc < 3) {
      fprintf(stderr, "usage: rec_replay RECORDING FIFO_PREFIX [WARM_SECONDS]\n");
      return 2;
   }
   const unsigned warm = argc > 3 ? (unsigned)strtoul(argv[3], NULL, 0) : 20;
   char path[512];
   const int rec = open(argv[1], O_RDONLY);
   snprintf(path, sizeof path, "%s.req", argv[2]);
   req = open(path, O_WRONLY | O_NONBLOCK);
   snprintf(path, sizeof path, "%s.rep", argv[2]);
   rep = open(path, O_RDONLY);
   if (rec < 0 || req < 0 || rep < 0) {
      fprintf(stderr, "cannot open the recording or the daemon's FIFOs\n");
      return 1;
   }
   static uint8_t buf[64u << 20];
   unsigned presents = 0, records = 0;
   int hello = 0;
   for (;;) {
      uint32_t h[4];
      if (read(rec, h, sizeof h) != (long)sizeof h)
         break;
      if (h[2] > sizeof buf) {
         fprintf(stderr, "record %u: %u bytes, too long\n", records, h[2]);
         return 1;
      }
      size_t got = 0;
      while (got < h[2]) {
         const long r = read(rec, buf + got, h[2] - got);
         if (r <= 0)
            break;
         got += (size_t)r;
      }
      if (got < h[2])
         break;
      records++;
      if (h[1] == 1 && hello)
         continue;
      if (send_all(h, sizeof h) || send_all(buf, h[2])) {
         fprintf(stderr, "the daemon went away at record %u\n", records);
         return 1;
      }
      if (h[1] == 1) {
         if (reply())
            return 1;
         hello = 1;
         sleep(warm);
      } else if (h[1] == 5) {
         if (reply())
            return 1;
         presents++;
      }
   }
   printf("replayed %u records, %u presents\n", records, presents);
   return 0;
}
