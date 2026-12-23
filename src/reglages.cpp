#include <Arduino.h>
#include <EEPROM.h>
#include "config.h"
#include "reglages.h"

#define EEPROM_ADDR_HEURE 951   // 950 = intervalle de synchro
#define EEPROM_ADDR_SEUIL 952   // 2 octets
#define EEPROM_ADDR_PAUSE 954   // 1 = pause jusqu'a REPRISE

static long pauseRestanteS = 0;

int heureEnvoi() {
  byte h = EEPROM.read(EEPROM_ADDR_HEURE);
  return (h >= 1 && h <= 23) ? h : HEURE_SMS_QUOTIDIEN;   // jamais regle : config.h
}

void reglerHeureEnvoi(int heure) {
  EEPROM.update(EEPROM_ADDR_HEURE, heure);
}

int seuilAlerteG() {
  unsigned int g;
  EEPROM.get(EEPROM_ADDR_SEUIL, g);
  return (g >= 50 && g <= 10000) ? g : (int)(ALERT_DELTA_KG * 1000);
}

void reglerSeuilAlerte(int grammes) {
  unsigned int g = grammes;
  EEPROM.put(EEPROM_ADDR_SEUIL, g);
}

void mettreEnPause(int heures) {      // -1 = jusqu'a REPRISE, 0 = reprise
  EEPROM.update(EEPROM_ADDR_PAUSE, heures < 0 ? 1 : 0);
  pauseRestanteS = heures > 0 ? heures * SECONDES_PAR_HEURE : 0;
}

bool alertesEnPause() {
  return pauseRestanteS > 0 || EEPROM.read(EEPROM_ADDR_PAUSE) == 1;
}

void reglagesAjouterSecondes(unsigned long s) {
  if (pauseRestanteS > 0) pauseRestanteS -= s;
}