#include <Arduino.h>
#include <EEPROM.h>
#include "config.h"
#include "scale.h"
#include "reglages.h"

// --- Instanciation des 4 balances ---
// Les 4 HX711 partagent CLK : ils doivent etre lus TOUS EN MEME TEMPS.
static const int   PINS_DT[NB_CAPTEURS]      = {DT1, DT2, DT3, DT4};
static const float FACTEURS_CAL[NB_CAPTEURS] = {CAL_AG, CAL_ARG, CAL_ARD, CAL_AD};
static long  OFFSETS[NB_CAPTEURS]      = {OFFSET_AG, OFFSET_ARG, OFFSET_ARD, OFFSET_AD};

Mesure mesureActuelle;
Mesure mesurePrecedente;
Mesure mesureAvantAlerte;
Mesure mesuresConfirmation[ALERT_CONFIRMATIONS];

static long brut[NB_CAPTEURS];          // moyenne brute, utile pour calibrer
static bool referenceValide = false;

#define EEPROM_ADDR_TARE 900   // 64 est réservé aux utilisateurs

struct Tare {
  long config[NB_CAPTEURS];    // offsets de config.h au moment de la tare
  long offsets[NB_CAPTEURS];
};
static const long OFFSETS_CONFIG[NB_CAPTEURS] = {OFFSET_AG, OFFSET_ARG, OFFSET_ARD, OFFSET_AD};

static void chargerTare() {
  Tare t;
  EEPROM.get(EEPROM_ADDR_TARE, t);
  if (memcmp(t.config, OFFSETS_CONFIG, sizeof(t.config)) != 0) return;
  memcpy(OFFSETS, t.offsets, sizeof(OFFSETS));
}

static void reveillerCapteurs() {
  digitalWrite(CLK, LOW);
  delay(DELAI_STABILISATION);
}

static void endormirCapteurs() {
  digitalWrite(CLK, HIGH);              // CLK haut > 60 us : les 4 HX711 dorment
}

static bool attendreCapteurs(unsigned long timeoutMs) {
  unsigned long debut = millis();
  while (millis() - debut < timeoutMs) {
    bool prets = true;
    for (int i = 0; i < NB_CAPTEURS; i++) {
      if (digitalRead(PINS_DT[i]) == HIGH) prets = false;
    }
    if (prets) return true;
  }
  return false;
}

static void impulsionClk() {
  digitalWrite(CLK, HIGH);
  delayMicroseconds(1);
  digitalWrite(CLK, LOW);
  delayMicroseconds(1);
}

// Une conversion des 4 capteurs avec les memes impulsions d'horloge (gain 128)
static bool lireBrut(long valeurs[NB_CAPTEURS]) {
  if (!attendreCapteurs(1000)) return false;    // capteur muet apres 1 s
  unsigned long v[NB_CAPTEURS] = {};
  noInterrupts();
  for (int bit = 0; bit < 24; bit++) {
    digitalWrite(CLK, HIGH);
    delayMicroseconds(1);
    for (int i = 0; i < NB_CAPTEURS; i++) v[i] = (v[i] << 1) | digitalRead(PINS_DT[i]);
    digitalWrite(CLK, LOW);
    delayMicroseconds(1);
  }
  impulsionClk();                               // 25e impulsion : gain 128
  interrupts();
  // Les OFFSET_xx de config.h sont en format "decale" (0 a 16777215)
  for (int i = 0; i < NB_CAPTEURS; i++) valeurs[i] = v[i] ^ 0x800000UL;
  return true;
}

static bool lireMasses(Mesure &m) {
  long somme[NB_CAPTEURS] = {};
  for (int n = 0; n < nombreMesuresMasse; n++) {
    long v[NB_CAPTEURS];
    if (!lireBrut(v)) return false;
    for (int i = 0; i < NB_CAPTEURS; i++) somme[i] += v[i];
  }
  m.totalKg = 0;
  for (int i = 0; i < NB_CAPTEURS; i++) {
    brut[i] = somme[i] / nombreMesuresMasse;
    m.masseKg[i] = (brut[i] - OFFSETS[i]) / FACTEURS_CAL[i];
    m.totalKg += m.masseKg[i];
  }
  return true;
}

static Variation detecterVariation(const Mesure &avant, const Mesure &apres) {
  float ecartKg = apres.totalKg - avant.totalKg;

  Variation sens = STABLE;
  float seuilKg = seuilAlerteG() / 1000.0;
  if (ecartKg >  seuilKg) sens = HAUSSE;
  if (ecartKg < -seuilKg) sens = BAISSE;
  return sens;
}

void initialiserCapteursMasse() {
  pinMode(CLK, OUTPUT);
  for (int i = 0; i < NB_CAPTEURS; i++) pinMode(PINS_DT[i], INPUT);
  // Mesure de reference au demarrage
  chargerTare();
  reveillerCapteurs();
  referenceValide = lireMasses(mesurePrecedente);
  if (!referenceValide) Serial.println(F("ERREUR : un capteur ne repond pas"));
  endormirCapteurs();
}

bool tarerCapteurs() {
  Mesure m;
  reveillerCapteurs();
  bool ok = lireMasses(m);
  endormirCapteurs();
  if (!ok) return false;
  for (int i = 0; i < NB_CAPTEURS; i++) {   // capteur débranché ou bloqué
    if (brut[i] == 0 || brut[i] == 16777215L ||
        brut[i] == 8388607L || brut[i] == 8388608L) return false;
  }
  Tare t;
  memcpy(t.config, OFFSETS_CONFIG, sizeof(t.config));
  memcpy(t.offsets, brut, sizeof(t.offsets));
  EEPROM.put(EEPROM_ADDR_TARE, t);
  memcpy(OFFSETS, t.offsets, sizeof(OFFSETS));
  referenceValide = false;                  // évite une fausse alerte
  return true;
}

Variation mesureMasse() {
  Serial.println(F("Mesure de masse"));
  reveillerCapteurs();
  if (!lireMasses(mesureActuelle)) {
    endormirCapteurs();
    return ERREUR;
  }
  if (!referenceValide) {               // pas encore de point de comparaison
    mesurePrecedente = mesureActuelle;
    referenceValide = true;
  }
  mesureAvantAlerte = mesurePrecedente;

  Variation sens = detecterVariation(mesurePrecedente, mesureActuelle);
  int nbConfirmations = 0;

  // Variation détectée : mesure supplementaires
  while (sens != STABLE && nbConfirmations < ALERT_CONFIRMATIONS) {
    delay(ALERT_CONFIRM_DELAI);
    Mesure &confirmation = mesuresConfirmation[nbConfirmations];
    if (!lireMasses(confirmation)) {
      sens = ERREUR;
      break;
    }
    nbConfirmations++;
    if (detecterVariation(mesurePrecedente, confirmation) != sens) sens = STABLE;
  }

  if (sens == ERREUR) {
    endormirCapteurs();
    return ERREUR;
  }

  // La dernière mesure faite devient la référence du prochain cycle
  if (nbConfirmations > 0) mesurePrecedente = mesuresConfirmation[nbConfirmations - 1];
  else                     mesurePrecedente = mesureActuelle;

  endormirCapteurs();
  Serial.print(F("Masse total mesurée : "));
  Serial.println(mesureActuelle.totalKg);
  for (int i = 0; i < NB_CAPTEURS; i++) {
    Serial.print(F("  capteur ")); Serial.print(i + 1);
    Serial.print(F(" : ")); Serial.print(mesureActuelle.masseKg[i]);
    Serial.print(F(" kg, brut ")); Serial.println(brut[i]);
  }
  return sens;
}

// Fonction de test
Variation testerCapteursEtVariations() {
  Serial.println(F("\n----------------------------------------"));
  Serial.println(F("=== DIAGNOSTIC EN DIRECT ==="));
  
  reveillerCapteurs();

  // Lecture directe des poids capteur par capteur
  if (!lireMasses(mesureActuelle)) {
    Serial.println(F("ERREUR : un capteur ne répond pas"));
    endormirCapteurs();
    return ERREUR;
  }

  Serial.print(F("Masse AG  : ")); Serial.println(mesureActuelle.masseKg[0]);
  Serial.print(F("Masse ArG : ")); Serial.println(mesureActuelle.masseKg[1]);
  Serial.print(F("Masse ArD : ")); Serial.println(mesureActuelle.masseKg[2]);
  Serial.print(F("Masse AD  : ")); Serial.println(mesureActuelle.masseKg[3]);
  Serial.print(F("TOTAL     : ")); Serial.println(mesureActuelle.totalKg);
  for (int i = 0; i < NB_CAPTEURS; i++) { Serial.print(F("Brut ")); Serial.println(brut[i]); }

  Variation sens = detecterVariation(mesurePrecedente, mesureActuelle);
  
  Serial.print(F("Etat détecté : "));
  if (sens == STABLE) Serial.println(F("STABLE (0)"));
  else if (sens == HAUSSE) Serial.println(F("HAUSSE (1)"));
  else if (sens == BAISSE) Serial.println(F("BAISSE (2)"));

  mesurePrecedente = mesureActuelle;
  endormirCapteurs();
  return sens;
}