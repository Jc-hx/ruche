#include <Arduino.h>
#include "commands.h"
#include "modem.h"
#include "users.h"
#include "rapport.h"
#include "utils.h"

#define MAX_SMS_PAR_PASSAGE 3      // limite la consommation

void commandesTraiter() {
  for (int n = 0; n < MAX_SMS_PAR_PASSAGE; n++) {
    int index;
    char numero[20];
    char commande[24];
    if (!modemLireSms(index, numero, sizeof(numero), commande, sizeof(commande))) return;
    modemSupprimerSms(index);      // avant de repondre : jamais traite 2 fois

    const char *prenom = prenomDe(numero);
    if (prenom == nullptr) {
      Serial.println(F("** SMS d'un numero inconnu : ignore"));
      continue;
    }
    Serial.print(F("** Commande recue : ")); Serial.println(commande);

    char reponse[161];
    if (strncasecmp_P(commande, PSTR("STATUS"), 6) == 0) {
      construireRapport(reponse, sizeof(reponse), mesureBatterie());
    } else {
      strcpy_P(reponse, PSTR("Commande inconnue. Essaie STATUS"));
    }
    modemEnvoyerSms(numero, "Re", prenom, reponse);
  }
}