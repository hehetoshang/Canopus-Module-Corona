#ifndef CORONA_BAND10_PORT_H
#define CORONA_BAND10_PORT_H

struct canopus_context_v1;

#define CORONA_BAND10_VERSION "0.3.6"

int band10_receive_start(const struct canopus_context_v1 *ctx);
void band10_receive_stop(void);
int band10_receive_active(void);

#endif
