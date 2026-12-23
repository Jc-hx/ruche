#include <Arduino.h>
#include "config.h"
#include "users.h"
#include "modem.h"
#include "secrets.h"
#include "commands.h"

static const char *salutation() {
  if (horlogeValide() && horlogeSecondesDepuisMinuit() >= HEURE_BONSOIR * SECONDES_PAR_HEURE) return "Bonsoir";
  return "Bonjour";
}

bool envoyerATous(const char *texte) {
  Serial.println(F("--- SMS ---"));
  Serial.println(texte);

  bool auMoinsUn = false;
  Serial.println(F("** Allumage du modem, patience..."));
  if (modemOuvrirSms()) {
    for (int i = 0; i < NB_NUMEROS; i++) {
      bool ok = modemEnvoyerSms(NUMEROS[i], salutation(), PRENOMS[i], texte);
      if (!ok) {                 // un seul nouvel essai
        delay(5000);
        ok = modemEnvoyerSms(NUMEROS[i], salutation(), PRENOMS[i], texte);
      }
      if (ok) auMoinsUn = true;
      Serial.print(F("** SMS pour ")); Serial.print(PRENOMS[i]);
      Serial.println(ok ? F(" : ENVOYE") : F(" : ECHEC"));
    }
    commandesTraiter();
  } else {
    Serial.println(F("** Pas de reseau : aucun SMS envoye"));
  }
  modemFermerSms();
  return auMoinsUn;
}

const char *prenomDe(const char *numero) {
  for (int i = 0; i < NB_NUMEROS; i++) {
    if (strcmp(numero, NUMEROS[i]) == 0) return PRENOMS[i];
  }
  return nullptr;
}
