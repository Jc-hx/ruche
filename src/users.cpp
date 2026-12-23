#include <Arduino.h>
#include <EEPROM.h>
#include "config.h"
#include "users.h"
#include "modem.h"
#include "commands.h"
#include "secrets.h"

// --- Utilisateurs ajoutes par SMS, enregistres en EEPROM ---
#define EEPROM_ADDR_USERS 64
#define MAX_AJOUTES 4              // chaque utilisateur = des SMS et de la batterie en plus
#define MAGIE_USERS 0xA5

struct ListeAjoutes {
  byte magie;
  byte nombre;
  Utilisateur u[MAX_AJOUTES];
};

static void chargerListe(ListeAjoutes &l) {
  EEPROM.get(EEPROM_ADDR_USERS, l);
  if (l.magie != MAGIE_USERS || l.nombre > MAX_AJOUTES) {   // EEPROM vierge
    l.magie = MAGIE_USERS;
    l.nombre = 0;
  }
}

bool estAdmin(int i) {
  return i >= 0 && i < NB_NUMEROS;
}

bool lireUtilisateur(int i, Utilisateur &u) {
  if (estAdmin(i)) {
    strncpy(u.numero, NUMEROS[i], TAILLE_NUMERO - 1);
    strncpy(u.prenom, PRENOMS[i], TAILLE_PRENOM - 1);
    u.numero[TAILLE_NUMERO - 1] = '\0';
    u.prenom[TAILLE_PRENOM - 1] = '\0';
    return true;
  }
  ListeAjoutes l;
  chargerListe(l);
  int j = i - NB_NUMEROS;
  if (j < 0 || j >= l.nombre) return false;
  u = l.u[j];
  return true;
}

int chercherUtilisateur(const char *numero) {
  Utilisateur u;
  for (int i = 0; lireUtilisateur(i, u); i++) {
    if (strcmp(numero, u.numero) == 0) return i;
  }
  return -1;
}

const __FlashStringHelper *ajouterUtilisateur(const char *numero, const char *prenom) {
  if (chercherUtilisateur(numero) >= 0) return F("Ce numero existe deja");
  ListeAjoutes l;
  chargerListe(l);
  if (l.nombre >= MAX_AJOUTES) return F("Liste pleine");
  strcpy(l.u[l.nombre].numero, numero);       // tailles verifiees par commands.cpp
  strcpy(l.u[l.nombre].prenom, prenom);
  l.nombre++;
  EEPROM.put(EEPROM_ADDR_USERS, l);
  return F("Utilisateur ajoute");
}

bool supprimerUtilisateur(const char *numero) {
  ListeAjoutes l;
  chargerListe(l);
  for (int i = 0; i < l.nombre; i++) {
    if (strcmp(numero, l.u[i].numero) != 0) continue;
    for (int k = i; k < l.nombre - 1; k++) l.u[k] = l.u[k + 1];
    l.nombre--;
    EEPROM.put(EEPROM_ADDR_USERS, l);
    return true;
  }
  return false;
}

// --- Envoi a tous ---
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
    Utilisateur u;
    for (int i = 0; lireUtilisateur(i, u); i++) {
      bool ok = modemEnvoyerSms(u.numero, salutation(), u.prenom, texte);
      if (!ok) {                 // un seul nouvel essai
        delay(5000);
        ok = modemEnvoyerSms(u.numero, salutation(), u.prenom, texte);
      }
      if (ok) auMoinsUn = true;
      Serial.print(F("** SMS pour ")); Serial.print(u.prenom);
      Serial.println(ok ? F(" : ENVOYE") : F(" : ECHEC"));
    }
    commandesTraiter();
  } else {
    Serial.println(F("** Pas de reseau : aucun SMS envoye"));
  }
  modemFermerSms();
  return auMoinsUn;
}