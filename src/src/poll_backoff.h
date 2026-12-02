#pragma once
#include <stdint.h>
// Controle das consultas GET_REPORT do mouse.
// Antes: apos 5 falhas seguidas o plugin parava de consultar o mouse ate o dispositivo ser reaberto.
// Agora: apos 5 falhas seguidas ele faz uma pausa (250 ms, dobrando ate 4 s) e tenta de novo, sem desistir.
struct PollBackoff {
    unsigned fails;
    uint64_t next;   // proximo instante (us) em que a consulta e permitida
    uint64_t pause;  // pausa atual depois de uma rajada de falhas
};
static const unsigned kPollMaxFails=5;
static const uint64_t kPollInterval=8000,kPollPauseMin=250000,kPollPauseMax=4000000;
static inline bool backoff_due(const PollBackoff &b,uint64_t now) {return now>=b.next;}
static inline void backoff_ok(PollBackoff &b,uint64_t now) {b.fails=0;b.pause=0;b.next=now+kPollInterval;}
static inline void backoff_fail(PollBackoff &b,uint64_t now) {
    if(++b.fails<kPollMaxFails){b.next=now+kPollInterval;return;}
    b.fails=0;
    b.pause=b.pause?(b.pause*2>kPollPauseMax?kPollPauseMax:b.pause*2):kPollPauseMin;
    b.next=now+b.pause;
}
