#include <Arduino.h>
#include <LowPower.h>
#include "config.h"
#include "modem.h"
#include "scale.h"
#include "commands.h"
#include "users.h"
#include "rapport.h"
#include "utils.h"
#include "reglages.h"

#if TEST_NITZ
#include <SoftwareSerial.h>
static SoftwareSerial modemTest(MODEM_RX, MODEM_TX);

static void commandeAT(const char *commande, unsigned long attenteMs = 1000) {
  Serial.print(F("> ")); Serial.println(commande);
  modemTest.println(commande);
  unsigned long debut = millis();
  while (millis() - debut < attenteMs) {
    while (modemTest.available()) Serial.write(modemTest.read());
  }
  Serial.println();
}
#endif

static long secondesDepuisMesure = MESURE_PERIODE_S;   // mesure dès le démarrage
static bool rapportEnvoye;
static bool synchroAvantEnvoiFaite = false;
#define HEURE_ENVOI_S (heureEnvoi() * SECONDES_PAR_HEURE + MINUTE_SMS_QUOTIDIEN * 60L)
static long secondesDepuisRapport = 0;
static long attenteNouvelEssaiS = 0;    // apres un echec d'envoi du rapport
static byte essaisRapport = 0;

static void dormir() {
  dormir8s();
  horlogeAjouterSecondes(8);
  secondesDepuisMesure += 8;
  secondesDepuisRapport += 8;
  if (attenteNouvelEssaiS > 0) attenteNouvelEssaiS -= 8;
}

static bool envoyerAlerteBatterie(int seuil) {
  char texte[48];
  snprintf_P(texte, sizeof(texte), PSTR("ALERTE\nBatterie inferieure a %d%%"), seuil);
  return envoyerATous(texte);
}

static void afficherEtat() {
  long s = horlogeSecondesDepuisMinuit();
  long reste = MESURE_PERIODE_S - secondesDepuisMesure;
  Serial.print(F("** Veille. Heure "));
  if (horlogeValide()) {
    Serial.print(s / 3600); Serial.print('h'); Serial.print((s % 3600) / 60);
  } else {
    Serial.print(F("inconnue"));
  }
  Serial.print(F(", rapport du jour ")); Serial.print(rapportEnvoye ? F("envoye") : F("non envoye"));
  Serial.print(F(", prochaine mesure dans ")); Serial.print(reste > 0 ? reste : 0);
  Serial.println(F(" s"));
}

static void faireMesure() {
  char texte[161];
  Variation variation = mesureMasse();
  int batteriePct = mesureBatterie();

  static bool panneSignalee = false;       // une seule alerte par panne
  bool aAlerter = variation != STABLE;
  if (variation == ERREUR) {
    aAlerter = !panneSignalee;
    panneSignalee = true;
  } else {
    panneSignalee = false;
    int heure = horlogeValide() ? horlogeSecondesDepuisMinuit() / 3600 : 0;
    noterMesure((long)(mesureActuelle.totalKg * 1000), heure);
  }
  if (aAlerter && (variation == ERREUR || !alertesEnPause())) {
    construireAlerte(texte, sizeof(texte), variation, batteriePct);
    envoyerATous(texte);
    noterAlerteEnvoyee();
  }

  static AlerteBatterie enAttente = BATT_OK;   // alerte pas encore partie
  static byte essais = 0;
  AlerteBatterie nouvelle = verifierBatterie(batteriePct);
  if (nouvelle != BATT_OK) {
    enAttente = nouvelle;
    essais = 0;
  }
  if (batteriePct > 50) enAttente = BATT_OK;   // batterie rechargée
  if (enAttente != BATT_OK) {
    bool ok = envoyerAlerteBatterie(enAttente == BATT_10 ? 10 : 30);
    if (ok || ++essais >= 3) enAttente = BATT_OK;
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println(F("=== Initialisation Arduino Nano ==="));
  pinMode(buttonPin, INPUT_PULLUP);
  pinMode(buzzerPin, OUTPUT);
  initialiserCapteursMasse();
  initialiserRapport();
  rapportEnvoye = rapportDejaEnvoye();

  #if !(TEST_CAPTEURS || TEST_BATTERIE || TEST_HORLOGE || TEST_NITZ || TEST_RAPPORT || TEST_SMS)
    bipper();                   // les 3 bips du démarrage, comme avant
    synchroniserHeure();        // l'heure doit être connue avant le message
    envoyerInitialisation();
  #endif
}

void loop() {

#if TEST_CAPTEURS
  testerCapteursEtVariations();
  delay(5000);

#elif TEST_BATTERIE
  mesureBatterie();
  delay(5000);

#elif TEST_HORLOGE
  static int numeroEssai = 0;
  numeroEssai++;

  unsigned long debut = millis();
  bool heureRecue = synchroniserHeure();
  unsigned long dureeS = (millis() - debut) / 1000;

  long s = horlogeSecondesDepuisMinuit();
  Serial.print(F("Essai ")); Serial.print(numeroEssai);
  Serial.print(F(" : ")); Serial.print(heureRecue ? F("OK") : F("ECHEC"));
  Serial.print(F(" en ")); Serial.print(dureeS); Serial.println(F(" s"));
  Serial.print(F("Heure : "));
  Serial.print(s / 3600); Serial.print(':');
  Serial.print((s % 3600) / 60); Serial.print(':');
  Serial.println(s % 60);
  Serial.println();

  delay(10000);

#elif TEST_NITZ
  const long vitesses[] = {9600, 115200};
  pinMode(MODEM_PWR, OUTPUT);
  digitalWrite(MODEM_PWR, LOW);          // vraie coupure
  delay(3000);
  digitalWrite(MODEM_PWR, HIGH);
  delay(5000);

  for (int i = 0; i < 2; i++) {
    Serial.print(F("=== Vitesse ")); Serial.println(vitesses[i]);
    modemTest.end();
    modemTest.begin(vitesses[i]);
    commandeAT("AT", 1500);
    commandeAT("AT", 1500);
  }

  digitalWrite(MODEM_PWR, LOW);
  Serial.println(F("=== Fin ==="));
  while (true) {}

#elif TEST_RAPPORT
  mesureMasse();
  noterMesure((long)(mesureActuelle.totalKg * 1000), 12);
  char texte[161];
  construireRapport(texte, sizeof(texte), 75);
  Serial.println(texte);
  construireDetails(texte, sizeof(texte), 20);
  Serial.println(texte);
  delay(5000);

#elif TEST_SMS
  envoyerATous("Test ruche");
  delay(60000);
  
  #else
  if (boutonAppuye) {
    Serial.println(F("** Bouton : rapport demande"));
    bipper();
    while (digitalRead(buttonPin) == LOW) {}   // attend le relâchement
    faireMesure();                  // masse a jour avant le rapport
    secondesDepuisMesure = 0;
    envoyerRapport(false);
    boutonAppuye = false;
  }

  if (horlogeSynchroNecessaire()) synchroniserHeure();

  // Mesurer AVANT le rapport (sinon masse vide au demarrage)
  if (secondesDepuisMesure >= MESURE_PERIODE_S) {
    faireMesure();
    secondesDepuisMesure = 0;
  }

  long heureS = horlogeSecondesDepuisMinuit();
  if (heureS < HEURE_ENVOI_S - AVANCE_SYNCHRO_S) {
    synchroAvantEnvoiFaite = false;
  } else if (heureS < HEURE_ENVOI_S && !synchroAvantEnvoiFaite) {
    synchroniserHeure();
    synchroAvantEnvoiFaite = true;
    heureS = horlogeSecondesDepuisMinuit();
  }

  if (horlogeValide()) {
    if (heureS < HEURE_ENVOI_S - SECONDES_PAR_HEURE) {
      rapportEnvoye = false;
      essaisRapport = 0;
      memoriserRapportEnvoye(false);
    } else if (heureS >= HEURE_ENVOI_S && !rapportEnvoye && attenteNouvelEssaiS <= 0) {
      if (envoyerRapport(true)) {
        secondesDepuisRapport = 0;
        rapportEnvoye = true;
        memoriserRapportEnvoye(true);
      } else {
        if (essaisRapport < 3) essaisRapport++;
        attenteNouvelEssaiS = essaisRapport < 3 ? MESURE_PERIODE_S
                                                : 2 * SECONDES_PAR_HEURE;
      }
    }
  } else if (secondesDepuisRapport >= SECOURS_DELAI_S) {
    envoyerRapport(true);          // sans heure : un seul essai par 24 h
    secondesDepuisRapport = 0;
  }

  static byte cycles = 0;               // un message par minute environ
  if (cycles == 0) afficherEtat();
  cycles = (cycles + 1) % 8;

  dormir();
#endif
}