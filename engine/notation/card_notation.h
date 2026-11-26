/* Kurznotation für einzelne Karten (RULES.md N-01 … N-07). */
#ifndef WIZARD_NOTATION_CARD_NOTATION_H
#define WIZARD_NOTATION_CARD_NOTATION_H

#include <stddef.h>

#include "core/card.h"

typedef enum {
    NOTE_OK = 0,
    NOTE_ERR_NULL,        /* NULL-Zeiger übergeben */
    NOTE_ERR_EMPTY,       /* leeres Token */
    NOTE_ERR_UNKNOWN,     /* unbekanntes Token */
    NOTE_ERR_BAD_VALUE,   /* Zahlenkarte mit ungültigem Wert (b0, b14, b01, b) */
    NOTE_ERR_BAD_SUFFIX,  /* falscher oder unerlaubter Zusatz nach ':' */
    NOTE_ERR_BUFFER,      /* Ausgabepuffer zu klein */
    NOTE_ERR_INVALID,     /* ungültige Karte/Kombination beim Formatieren */
} NotationError;

/* Zusatz eines Tokens (N-05). */
typedef enum {
    MOD_NONE = 0,     /* Karte auf der Hand / ohne Zusatz */
    MOD_SUIT,         /* JO:x, WO:x – gespielt in Farbe `suit` */
    MOD_AS_WIZARD,    /* GW:W */
    MOD_AS_JESTER,    /* GW:N */
} CardMod;

typedef struct {
    Card card;   /* bei W/N das kanonische Exemplar (kleinste ID, N-03) */
    CardMod mod;
    Suit suit;   /* nur bei MOD_SUIT gesetzt, sonst SUIT_NONE */
} CardToken;

/* Längster formatierter Token ist „JO:r“/„y13“ – 8 Byte genügen inkl. NUL. */
enum { CARD_TOKEN_MAX = 8 };

/* Parst einen NUL-terminierten Token. Bei Fehler bleibt *out unverändert. */
NotationError notation_parse_card(const char *s, CardToken *out);
/* Wie oben, aber für die ersten `len` Zeichen (für spätere Tokenizer). */
NotationError notation_parse_card_n(const char *s, size_t len, CardToken *out);

/* Formatiert kanonisch (N-07) nach buf (Kapazität cap inkl. NUL). */
NotationError notation_format_token(const CardToken *tok, char *buf, size_t cap);
/* Formatiert eine Karte ohne Zusatz. */
NotationError notation_format_card(Card c, char *buf, size_t cap);

/* N-03: Wählt für W/N das kleinste noch in `available` liegende Exemplar,
 * bei anderen Karten die Karte selbst, falls verfügbar. CARD_NONE, wenn keins frei ist. */
Card notation_pick_copy(Card c, CardSet available);

/* Lesbare Fehlermeldung (deutsch). */
const char *notation_strerror(NotationError e);

#endif
