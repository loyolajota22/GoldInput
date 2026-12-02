#include <assert.h>
#include <stdio.h>
#include "../src/poll_backoff.h"
int main() {
    PollBackoff b={};uint64_t t=1000;
    assert(backoff_due(b,t));
    // Falhas isoladas: continua consultando no intervalo normal.
    for(unsigned i=0;i<kPollMaxFails-1;++i){backoff_fail(b,t);assert(!backoff_due(b,t) && backoff_due(b,t+kPollInterval));t+=kPollInterval;}
    // A quinta falha seguida inicia uma pausa, mas NAO desiste para sempre.
    backoff_fail(b,t);assert(b.fails==0 && b.pause==kPollPauseMin);
    assert(!backoff_due(b,t+kPollPauseMin-1) && backoff_due(b,t+kPollPauseMin));
    t+=kPollPauseMin;
    // Rajadas seguidas dobram a pausa ate o limite.
    uint64_t expected=kPollPauseMin;
    for(unsigned burst=0;burst<20;++burst) {
        for(unsigned i=0;i<kPollMaxFails;++i)backoff_fail(b,t);
        expected=expected*2>kPollPauseMax?kPollPauseMax:expected*2;
        assert(b.pause==expected && b.pause<=kPollPauseMax && b.next==t+b.pause);
        t=b.next;
    }
    assert(b.pause==kPollPauseMax);
    // Um sucesso zera tudo e volta ao intervalo normal.
    backoff_ok(b,t);assert(b.fails==0 && b.pause==0 && b.next==t+kPollInterval);
    backoff_fail(b,t);backoff_fail(b,t);backoff_ok(b,t);assert(b.fails==0);
    for(unsigned i=0;i<kPollMaxFails;++i)backoff_fail(b,t);
    assert(b.pause==kPollPauseMin);
    puts("PASS: mouse GET_REPORT backoff never gives up, caps pauses, resets on success");
}
