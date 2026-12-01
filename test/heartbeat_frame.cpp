// Le battement de coeur, a l'octet pres.
//
// C'est le relais qui sait quelle carte parle : il l'a appris du jeton, a la
// poignee de main. Le battement ne porte donc ni identite de carte ni widget :
// neuf octets, toujours les memes (PROTOCOL-2.0.md §4). Le serveur s'en sert
// pour relancer son delai de silence ; s'ils changent, il ne les reconnait plus.
#include "core/BinaryCodec.hpp"
using namespace iiot;

static int failures = 0;
#define CHECK(cond, quoi) do { if(!(cond)) { printf("ECHEC: %s\n", quoi); failures++; } } while(0)

int main() {
    // Ce que l'ancien encodeur generique produisait sans nom de carte : le
    // battement n'a pas bouge d'un octet en le remplacant.
    static const uint8_t ATTENDU[9] = { 0xAA, 0x01, 0x04, 0x00, 0x00, 0x00, 0xFE, 0x00, 0xC2 };

    uint8_t frame[16];
    size_t n = BinaryCodec::encodeHeartbeat(frame, sizeof(frame));
    CHECK(n == 9, "neuf octets");
    CHECK(memcmp(frame, ATTENDU, sizeof(ATTENDU)) == 0, "les memes octets que la doc du protocole");
    CHECK(frame[4] == 0, "DEV_COUNT = 0 : aucun identifiant invente");

    uint8_t petit[8];
    CHECK(BinaryCodec::encodeHeartbeat(petit, sizeof(petit)) == 0, "un tampon trop court est refuse");

    printf(failures ? "%d FAILURE(S)\n" : "all pass\n", failures);
    return failures;
}
