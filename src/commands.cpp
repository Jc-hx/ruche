#include <Arduino.h>
#include "commands.h"
#include "modem.h"
#include "users.h"
#include "rapport.h"
#include "utils.h"
#include "scale.h"
#include "modem.h"
#include "reglages.h"

#define MAX_SMS_PAR_PASSAGE 3      // limite la consommation
#define TAILLE_REPONSE 145         // laisse la place a "Re Prenom,"

// Accepte 06..., 07... ou +33... ; ecrit le format +33... dans sortie
static bool lireNumero(const char *mot, char *sortie) {
  if (mot == nullptr) return false;
  size_t n = 0;
  if (mot[0] == '0' && strlen(mot) == 10) {
    strcpy_P(sortie, PSTR("+33"));
    n = 3;
    mot++;
  } else if (mot[0] == '+') {
    sortie[n++] = *mot++;
  } else {
    return false;
  }
  while (*mot) {
    if (!isDigit(*mot) || n >= TAILLE_NUMERO - 1) return false;
    sortie[n++] = *mot++;
  }
  sortie[n] = '\0';
  return n >= 10;
}

static bool prenomValide(const char *p) {
  if (p == nullptr || strlen(p) >= TAILLE_PRENOM) return false;
  for (; *p; p++) {
    if (!isAlpha(*p) && *p != '-') return false;
  }
  return true;
}

static void listerUtilisateurs(char *reponse) {
  Utilisateur u;
  size_t n = 0;
  reponse[0] = '\0';
  for (int i = 0; n < TAILLE_REPONSE - 1 && lireUtilisateur(i, u); i++) {
    n += snprintf_P(reponse + n, TAILLE_REPONSE - n, PSTR("%s %s%s\n"),
                    u.prenom, u.numero, estAdmin(i) ? "*" : "");
  }
}

// Remplit reponse selon le SMS recu (le texte est decoupe en mots)
static void executer(char *commande, bool admin, char *reponse) {
  char *mot = strtok(commande, " ");
  char *arg1 = strtok(nullptr, " ");
  char *arg2 = strtok(nullptr, " ");
  if (mot == nullptr) mot = commande;

  // strcasecmp : majuscules et minuscules acceptees
  if (!strcasecmp_P(mot, PSTR("STATUS")) || !strcasecmp_P(mot, PSTR("S"))) {
    construireRapport(reponse, TAILLE_REPONSE, mesureBatterie());
  } else if (!strcasecmp_P(mot, PSTR("TARE")) || !strcasecmp_P(mot, PSTR("T"))) {
    strcpy_P(reponse, tarerCapteurs() ? PSTR("Tare faite")
                                      : PSTR("Tare refusee : capteur en defaut"));
  } else if (!strcasecmp_P(mot, PSTR("AJOUT")) || !strcasecmp_P(mot, PSTR("SUPPR")) ||
             !strcasecmp_P(mot, PSTR("LISTE"))) {
    char numero[TAILLE_NUMERO];
    if (!admin) {
      strcpy_P(reponse, PSTR("Reserve a l'admin"));
    } else if (!strcasecmp_P(mot, PSTR("LISTE"))) {
      listerUtilisateurs(reponse);
    } else if (!strcasecmp_P(mot, PSTR("AJOUT"))) {
      if (lireNumero(arg1, numero) && prenomValide(arg2)) {
        strcpy_P(reponse, (PGM_P)ajouterUtilisateur(numero, arg2));
      } else {
        strcpy_P(reponse, PSTR("Ecris : AJOUT 0612345678 Prenom (10 lettres max, sans accent)"));
      }
    } else {   // SUPPR
      bool ok = lireNumero(arg1, numero) && supprimerUtilisateur(numero);
      strcpy_P(reponse, ok ? PSTR("Utilisateur supprime") : PSTR("Numero introuvable ou admin"));
    }
  } else if (!strcasecmp_P(mot, PSTR("SYNC"))) {
    int heures = arg1 ? atoi(arg1) : 0;
    if (!admin) {
      strcpy_P(reponse, PSTR("Reserve a l'admin"));
    } else {
      if (heures >= 1 && heures <= 24) reglerIntervalleSync(heures);
      snprintf_P(reponse, TAILLE_REPONSE, PSTR("Synchro toutes les %d h (SYNC 1 a 24)"),
                 intervalleSyncHeures());
    }
  } else if (!strcasecmp_P(mot, PSTR("HEURE"))) {
    int h = arg1 ? atoi(arg1) : 0;
    if (!admin) {
      strcpy_P(reponse, PSTR("Reserve a l'admin"));
    } else {
      if (h >= 1 && h <= 23) reglerHeureEnvoi(h);
      snprintf_P(reponse, TAILLE_REPONSE, PSTR("Rapport a %d h (HEURE 1 a 23)"), heureEnvoi());
    }
  } else if (!strcasecmp_P(mot, PSTR("SEUIL"))) {
    long g = arg1 ? atol(arg1) : 0;
    if (!admin) {
      strcpy_P(reponse, PSTR("Reserve a l'admin"));
    } else {
      if (g >= 50 && g <= 10000) reglerSeuilAlerte(g);
      snprintf_P(reponse, TAILLE_REPONSE, PSTR("Alerte a %d g (SEUIL 50 a 10000)"), seuilAlerteG());
    }
  } else if (!strcasecmp_P(mot, PSTR("PAUSE"))) {
    int h = arg1 ? atoi(arg1) : 0;           // "24" ou "24H"
    if (h >= 1 && h <= 72) {
      mettreEnPause(h);
      snprintf_P(reponse, TAILLE_REPONSE, PSTR("Alertes de poids coupees %d h"), h);
    } else if (arg1 == nullptr) {
      mettreEnPause(-1);
      strcpy_P(reponse, PSTR("Alertes de poids coupees jusqu'a REPRISE"));
    } else {
      strcpy_P(reponse, PSTR("Ecris PAUSE ou PAUSE 1 a 72"));
    }
  } else if (!strcasecmp_P(mot, PSTR("REPRISE"))) {
    mettreEnPause(0);
    strcpy_P(reponse, PSTR("Alertes de poids reactivees"));
  } else {     // AIDE, ? ou commande inconnue
    strcpy_P(reponse, PSTR("S : etat\nT : tare\nAIDE\nPAUSE / REPRISE"));
    if (admin) strcat_P(reponse, PSTR("\nLISTE\nAJOUT 06.. Prenom\nSUPPR 06..\nSYNC 6\nHEURE 18\nSEUIL 100"));
  }
}

void commandesTraiter() {
  for (int n = 0; n < MAX_SMS_PAR_PASSAGE; n++) {
    int index;
    char numero[20];
    char commande[48];
    if (!modemLireSms(index, numero, sizeof(numero), commande, sizeof(commande))) return;
    modemSupprimerSms(index);      // avant de repondre : jamais traite 2 fois

    int i = chercherUtilisateur(numero);
    Utilisateur u;
    if (i < 0 || !lireUtilisateur(i, u)) {
      Serial.println(F("** SMS d'un numero inconnu : ignore"));
      continue;
    }
    Serial.print(F("** Commande recue : ")); Serial.println(commande);

    char reponse[TAILLE_REPONSE];
    executer(commande, estAdmin(i), reponse);
    modemEnvoyerSms(numero, "Re", u.prenom, reponse);
  }
}