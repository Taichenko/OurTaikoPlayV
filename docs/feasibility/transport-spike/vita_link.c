// Has the linker put the client together for the console, with what the port links. Compiled and linked, never run.
#include <psp2/kernel/processmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>
#include <stdlib.h>

#include "grpc_line.h"
#include "live.h"

int main(void) {
  static char memory[1024 * 1024] __attribute__((aligned(64)));
  static Live live;
  SceNetInitParam param = {memory, sizeof memory, 0};
  sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
  sceNetInit(&param);
  sceNetCtlInit();
  live_make(&live, 6);
  const GrpcLineOptions o = {.host = "localhost", .port = 443, .ca_file = "app0:cacert.pem", .user_agent = "OurTaikoPlay (PS Vita)",
      .connect_sec = 15, .ping_sec = 20, .ping_wait_sec = 10, .max_receive = 1 << 20, .inbox_most = 256 * 1024,
      .work = live_work, .leaving = live_leaving, .arrived = live_arrived, .user = &live};
  GrpcLine* line = grpc_line_open(&o);
  if (line) {
    const int stream = grpc_stream_open(line, "/ourtaiko.duo.v1.Duo/Connect", "");
    grpc_send(line, stream, "", 0, 0);
    for (GrpcEvent e; !grpc_take(line, &e) || !e.ended;) sceKernelDelayThread(16000);
    grpc_line_close(line);
  }
  sceKernelExitProcess(0);
  return 0;
}
