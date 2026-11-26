/* Regelkern: Zustand und Übergänge einer Runde (RULES.md R-03 … R-31).
 *
 * RoundState ist ein flaches Struct ohne Zeiger; Kopieren per Zuweisung oder memcpy genügt.
 * Im gesamten Regelkern gibt es kein malloc. */
#ifndef WIZARD_CORE_ROUND_H
#define WIZARD_CORE_ROUND_H

#include <stdbool.h>
#include <stdint.h>

#include "core/action.h"
#include "core/card.h"
#include "core/rng.h"

enum {
    MIN_PLAYERS = 3,
    MAX_PLAYERS = 6,
    MAX_ROUND_CARDS = 20,    /* größte Rundennummer (3 Spieler) */
    NO_PLAYER = 0xFF,
    MAX_LEGAL_ACTIONS = 32,  /* Obergrenze für round_legal_actions (Ausspielen: ≤ 27, Ansage: ≤ 21) */
};

/* Aktive Sonderkarten: Bit i steht für die Karte 60 + i (Drache … Gestaltwandler). */
#define SPECIAL_MASK_ALL 0x7F
#define SPECIAL_BIT(card) (1u << ((card) - CARD_DRAGON))

/* Regelkonfiguration. Die Defaults (rule_config_default) entsprechen RULES.md. */
typedef struct {
    uint8_t players;       /* 3–6 (R-03) */
    uint8_t special_mask;  /* aktive Sonderkarten; inaktive liegen von Anfang an „aus dem Spiel“ */
    bool house_rule;       /* R-11: Ansagesumme darf nicht r sein */
    /* Schalter für die Annahmen A-01, A-02, A-04, A-05; Default in Klammern. */
    bool dealer_may_pick_no_trump;  /* A-01 (false) */
    bool cloud_suit_any;            /* A-02 (true): sonst muss bei Bedienpflicht die Stichfarbe angesagt werden */
    bool cloud_keeps_house_rule;    /* A-04 (false): true = Wolke darf die Summe nicht auf r bringen */
    bool bomb_lead_binds_suit;      /* A-05 (false): true = Bombe als Eröffnung wirkt wie ein Narr (nächste
                                       Farbkarte bestimmt die Farbe UND die Bedienpflicht) */
    /* Zusatzschalter für einen in RULES.md nicht geregelten Fall (siehe Abschnitt 14). */
    bool cloud_before_juggler;      /* false: erst Jongleur-Weitergabe, dann Wolke */
} RuleConfig;

RuleConfig rule_config_default(int players);
/* Rundenzahl je Spieleranzahl (R-03): 3 → 20, 4 → 15, 5 → 12, 6 → 10; 0 bei ungültiger Zahl. */
int rounds_for_players(int players);
/* Karten, die im Spiel sind (67 minus inaktive Sonderkarten). */
CardSet rule_deck(const RuleConfig *cfg);

typedef enum {
    PHASE_TRUMP_CHOICE = 0,    /* Geber wählt Trumpffarbe (R-08) */
    PHASE_WEREWOLF_CHOICE,     /* Werwolf-Besitzer wählt Trumpf (R-09) */
    PHASE_BIDDING,             /* Ansagen (R-10, R-11) */
    PHASE_PLAY,                /* Ausspielen (R-12 … R-18) */
    PHASE_JUGGLER_PASS,        /* Jongleur: jeder wählt eine Karte zum Weitergeben (R-26) */
    PHASE_CLOUD_ADJUST,        /* Wolke: Gewinner ändert Ansage (R-27) */
    PHASE_ROUND_OVER,
} Phase;

/* Zustand einer Runde. Die Karten verteilen sich immer genau auf diese Orte:
 *   hands[p] | stack | played | out | aktueller Stich | Trumpfkarte (nur solange kein Werwolf-Tausch) */
typedef struct {
    CardSet hands[MAX_PLAYERS];
    CardSet stack;     /* verdeckter Reststapel ohne die aufgedeckte Karte */
    CardSet played;    /* alle Karten aus abgeschlossenen Stichen, auch aus Bomben-Stichen */
    CardSet out;       /* aus dem Spiel: inaktive Sonderkarten, Werwolf nach dem Tausch */
    RuleConfig cfg;
    uint8_t round;     /* Rundennummer r = Kartenzahl je Spieler (1-basiert) */
    uint8_t dealer;
    uint8_t phase;     /* Phase */
    uint8_t current;   /* Spieler, der entscheiden muss (nicht gültig in PHASE_ROUND_OVER) */
    uint8_t leader;    /* Eröffner des laufenden Stichs; nach einem Stich bereits der nächste Eröffner */
    uint8_t trick_len; /* Karten im laufenden Stich */
    uint8_t tricks_played;     /* abgeschlossene Stiche inkl. Bomben-Stiche */
    uint8_t bomb_tricks;       /* durch die Bombe entfernte Stiche */
    uint8_t bids_made;
    uint8_t pass_count;        /* Weitergabe-Entscheidungen, die schon gefallen sind */
    uint8_t werewolf_player;   /* Besitzer des Werwolfs (nach dem Tausch) oder NO_PLAYER */
    uint8_t trump_card;        /* ursprünglich aufgedeckte Karte oder CARD_NONE (Stapel war leer) */
    int8_t trump;              /* Trumpffarbe 0–3, SUIT_NONE = kein Trumpf */
    int8_t trick_suit;         /* Farbe des Stichs (R-13), SUIT_NONE solange keine Farbkarte liegt */
    bool trick_free;           /* Stich ist frei: keine Bedienpflicht (R-17, O-01) */
    bool juggler_pending;      /* Jongleur lag im letzten Stich, Weitergabe steht aus */
    bool cloud_pending;        /* Wolke lag im letzten Stich, Gewinner (= leader) muss ändern */
    int8_t bids[MAX_PLAYERS];
    uint8_t tricks_won[MAX_PLAYERS];
    Card trick_card[MAX_PLAYERS];  /* in Spielreihenfolge ab leader */
    uint8_t trick_var[MAX_PLAYERS];/* Jongleur/Wolke: angesagte Farbe; Gestaltwandler: GW_AS_* */
    Card pass_pick[MAX_PLAYERS];   /* gewählte Weitergabe-Karten (bleiben bis zum Tausch auf der Hand) */
} RoundState;

_Static_assert(sizeof(RoundState) < 1024, "RoundState muss unter 1 KB bleiben");

/* Ergebnis von round_setup / round_init. */
typedef enum {
    SETUP_OK = 0,
    SETUP_ERR_NULL,
    SETUP_ERR_PLAYERS,   /* Spieleranzahl oder Sonderkarten-Maske ungültig */
    SETUP_ERR_ROUND,     /* Rundennummer außerhalb 1 … Rundenzahl */
    SETUP_ERR_DEALER,
    SETUP_ERR_HANDS,     /* Handgröße falsch, Karten doppelt oder nicht im Spiel */
    SETUP_ERR_TRUMP,     /* Trumpfkarte ungültig/fehlt */
    SETUP_ERR_NOTATION,  /* Kurznotation nicht lesbar (nur round_setup_notation) */
} SetupStatus;

const char *setup_strerror(SetupStatus e);

/* Wie round_init, aber mit vorgegebenen Händen und aufgedeckter Karte (Tests).
 * `trump_card` darf CARD_NONE sein, wenn kein Stapel übrig bleibt. Werwolf-Tausch (R-09) und
 * Trumpfbestimmung (R-07) werden hier ausgeführt; die Runde steht danach in PHASE_TRUMP_CHOICE,
 * PHASE_WEREWOLF_CHOICE oder PHASE_BIDDING. */
SetupStatus round_setup(RoundState *s, const RuleConfig *cfg, int round, int dealer,
                        const CardSet *hands, Card trump_card);

/* Mischt, teilt aus und deckt die Trumpfkarte auf. */
SetupStatus round_init(RoundState *s, const RuleConfig *cfg, int round, int dealer, Rng *rng);

/* Ereignis einer Aktion (für Logs, Replay und später die Merkmale der Netze). */
typedef struct {
    Action action;           /* ausgeführte Aktion */
    uint8_t actor;           /* Spieler, der entschieden hat */
    uint8_t phase;           /* Phase vor der Aktion */
    Card card;               /* tatsächlich gespielte bzw. weitergegebene Karte (Exemplar), sonst CARD_NONE */
    bool trick_done;         /* der Stich wurde mit dieser Aktion abgeschlossen */
    bool trick_bombed;       /* … und enthielt die Bombe */
    uint8_t trick_winner;    /* Gewinner; bei Bombe: wer ohne Bombe gewonnen hätte (= nächster Eröffner) */
    uint8_t trick_leader;    /* Eröffner dieses Stichs */
    Card trick_cards[MAX_PLAYERS];   /* ab trick_leader */
    uint8_t trick_vars[MAX_PLAYERS];
    bool juggler_in_trick;
    bool cloud_in_trick;
    bool pass_done;          /* die Weitergabe wurde mit dieser Aktion ausgeführt */
    Card passed[MAX_PLAYERS];/* passed[p] = Karte, die p an p+1 abgegeben hat */
    int8_t bid_after;        /* nur bei ACT_CLOUD: neue Ansage */
} RoundEvent;

/* Legale Aktionen des aktuellen Spielers (Anzahl, höchstens MAX_LEGAL_ACTIONS), nach Index sortiert.
 * Gleichwertige Exemplare von Wizard/Narr erscheinen nur als Vertreter 52 bzw. 56. */
int round_legal_actions(const RoundState *s, Action *out);
/* Ist die Aktion jetzt erlaubt? Akzeptiert jedes Exemplar eines Wizards/Narren, das auf der Hand ist. */
bool round_is_legal(const RoundState *s, Action a);
/* Führt eine legale Aktion aus (im Debug-Build per assert geprüft). `ev` darf NULL sein. */
void round_apply_ev(RoundState *s, Action a, RoundEvent *ev);
static inline void round_apply(RoundState *s, Action a) { round_apply_ev(s, a, NULL); }

/* Stichfarbe und Freigabe nach dem Ausspielen einer Karte an Position `idx` des Stichs (R-13, R-17, O-01, A-05).
 * Gemeinsam genutzt von Regelkern und Informationszustand. `var`: Jongleur/Wolke Farbe, Gestaltwandler GW_AS_*. */
void round_track_play(int8_t *trick_suit, bool *trick_free, const RuleConfig *cfg, int idx, Card c, uint8_t var);

/* Ergebnis eines vollen Stichs (R-19 … R-25), nur aus öffentlichen Angaben berechnet. */
typedef struct {
    uint8_t winner_pos;  /* Position im Stich (0 = Eröffner); bei Bombe: wer ohne Bombe gewonnen hätte */
    bool bomb, juggler, cloud;
} TrickOutcome;

/* Wertet einen vollen Stich aus: `cards`/`vars` in Spielreihenfolge ab Eröffner, `players` Karten. */
void round_trick_outcome(int players, int trump, int trick_suit, const Card *cards, const uint8_t *vars,
                         TrickOutcome *out);

/* Spieler, der entscheiden muss; −1 wenn die Runde vorbei ist. */
static inline int round_current_player(const RoundState *s) {
    return s->phase == PHASE_ROUND_OVER ? -1 : (int)s->current;
}
static inline bool round_is_over(const RoundState *s) { return s->phase == PHASE_ROUND_OVER; }

/* Punkte der Runde (R-28, R-29), auch mitten in der Runde als „Stand, wenn jetzt Schluss wäre“. */
void round_scores(const RoundState *s, int *out);

/* Prüft die Invarianten des Zustands (jede Karte genau an einem Ort, Handgrößen, Stichzählung …).
 * NULL bei Erfolg, sonst eine kurze Fehlermeldung. */
const char *round_validate(const RoundState *s);

const char *phase_name(int phase);

#endif
