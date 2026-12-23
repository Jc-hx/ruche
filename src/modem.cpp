#include <Arduino.h>
#include <SoftwareSerial.h>
#include "config.h"
#include "modem.h"
#include "commands.h"
#include <EEPROM.h>
#include "reglages.h"

static SoftwareSerial modem(MODEM_RX, MODEM_TX);
static char tampon[80];

// --- Horloge interne ---
static unsigned long secondes = 0;       // secondes écoulées (modulo jour géré à la lecture)
static unsigned long resteMs = 0;
static unsigned long dernierMs = 0;
static unsigned long secondesDepuisSync = 0;
static unsigned long delaiAvantSync = 0; // 0 = synchro immédiate
static bool valide = false;

static void normaliserHorloge() {
  while (resteMs >= 1000) { resteMs -= 1000; secondes++; secondesDepuisSync++; }
}

static void rattraperMillis() {
  unsigned long maintenant = millis();
  resteMs += maintenant - dernierMs;
  dernierMs = maintenant;
  normaliserHorloge();
}

void horlogeAjouterSecondes(unsigned long s) {
  reglagesAjouterSecondes(s);
  rattraperMillis();
  secondes += s;
  secondesDepuisSync += s;
}

bool horlogeValide() { return valide; }

long horlogeSecondesDepuisMinuit() {
  rattraperMillis();
  return secondes % SECONDES_PAR_JOUR;
}

bool horlogeSynchroNecessaire() {
  rattraperMillis();
  return secondesDepuisSync >= delaiAvantSync;
}

// --- Dialogue avec le modem ---
// "attendu" est en flash (PSTR) pour economiser la RAM
static void journal(bool ok) {
#if SERIAL_DEBUG
  Serial.print(F("< ")); Serial.println(tampon);
  Serial.println(ok ? F("[OK]") : F("[ECHEC]"));
#endif
}

static bool attendre(PGM_P attendu, unsigned long timeoutMs) {
  tampon[0] = '\0';
  size_t n = 0;
  unsigned long debut = millis();
  while (millis() - debut < timeoutMs) {
    while (modem.available()) {
      if (n >= sizeof(tampon) - 1) {            // plein : on garde la fin
        n = sizeof(tampon) / 2;
        memmove(tampon, tampon + sizeof(tampon) - 1 - n, n);
      }
      tampon[n++] = modem.read();
      tampon[n] = '\0';
      if (strstr_P(tampon, attendu)) { journal(true); return true; }
      if (strstr_P(tampon, PSTR("ERROR"))) { journal(false); return false; }
    }
  }
  journal(false);
  return false;
}

static bool envoyer(const __FlashStringHelper *commande, PGM_P attendu, unsigned long timeoutMs) {
  while (modem.available()) modem.read();
  modem.println(commande);
#if SERIAL_DEBUG
  Serial.print(F("> ")); Serial.println(commande);
#endif
  return attendre(attendu, timeoutMs);
}

void modemAllumer() {
  pinMode(MODEM_PWR, OUTPUT);
  digitalWrite(MODEM_TX, HIGH);
  digitalWrite(MODEM_PWR, HIGH);
  delay(5000);
  // Le modem met un temps variable a demarrer : on insiste, aux deux vitesses
  for (int essai = 0; essai < 10; essai++) {
    modem.begin(MODEM_BAUD);
    if (envoyer(F("AT"), PSTR("OK"), 1000)) break;
    modem.end();
    modem.begin(115200);
    modem.println(F("AT+IPR=9600"));
    delay(500);
    modem.end();
  }
  modem.begin(MODEM_BAUD);
  envoyer(F("ATE0"), PSTR("OK"), 1000);
  envoyer(F("AT+CTZU=1"), PSTR("OK"), 1000);   // heure mise a jour par le reseau
}

void modemEteindre() {
  envoyer(F("AT+CPOF"), PSTR("OK"), 2000);     // arret propre
  delay(2000);
  modem.end();
  digitalWrite(MODEM_PWR, LOW);
  digitalWrite(MODEM_TX, LOW);                 // ne pas alimenter le modem par son RX
  delay(3000);                                 // vraie coupure avant un rallumage
}

static bool attendreReseau(unsigned long timeoutMs) {
  unsigned long debut = millis();
  while (millis() - debut < timeoutMs) {
    if (envoyer(F("AT+CEREG?"), PSTR("OK"), 1000) &&
        (strstr_P(tampon, PSTR(",1")) || strstr_P(tampon, PSTR(",5")))) return true;
    delay(2000);
  }
  return false;
}

// Ecrit sans depasser les "reste" caracteres restants du SMS
static void ecrireLentement(const char *texte, int &reste) {
  for (const char *c = texte; *c && reste > 0; c++, reste--) {
    modem.write(*c);
    delay(5);
  }
}

bool modemEnvoyerSms(const char *numero, const char *salut, const char *prenom, const char *texte) {
  while (modem.available()) modem.read();
  modem.print(F("AT+CMGS=\""));
  modem.print(numero);
  modem.println('"');
  if (!attendre(PSTR(">"), 5000)) {            // le modem attend le texte
    modem.write(27);                           // Echap : abandon
    return false;
  }
  int reste = 160;
  delay(200);
  ecrireLentement(salut, reste);
  ecrireLentement(" ", reste);
  ecrireLentement(prenom, reste);
  ecrireLentement(",\n", reste);
  ecrireLentement(texte, reste);
  modem.write(26);                             // Ctrl+Z : fin du message
  if (!attendre(PSTR("+CMGS:"), 30000)) return false;   // confirmation d'envoi
  attendre(PSTR("OK"), 5000);                  // laisse le modem terminer
  delay(1000);
  return true;
}

static int signalReseau = -1;          // 0 à 31, -1 = inconnu

static void lireSignal() {
  signalReseau = -1;
  if (!envoyer(F("AT+CSQ"), PSTR("OK"), 1000)) return;
  char *p = strstr_P(tampon, PSTR("+CSQ:"));
  if (!p) return;
  int valeur = atoi(p + 5);
  if (valeur <= 31) signalReseau = valeur;     // 99 = inconnu
}

int modemSignal() {
  return signalReseau;
}

bool modemOuvrirSms() {
  modemAllumer();
  if (!attendreReseau(30000)) return false;
  lireSignal();
  delay(5000);                     // le modem finit de démarrer
  for (int essai = 0; essai < 5; essai++) {
    if (envoyer(F("AT+CMGF=1"), PSTR("OK"), 2000) &&
        envoyer(F("AT+CSCS=\"GSM\""), PSTR("OK"), 2000)) return true;
    delay(2000);
  }
  return false;
}

void modemFermerSms() {
  modemEteindre();
}

static void mettreHorlogeAJour(long sec) {
  secondes = sec;
  resteMs = 0;
  dernierMs = millis();
  valide = true;
}

// Lit "+CCLK: "26/11/14,15:42:07+04" et renvoie les secondes depuis minuit
static bool lireHeureModem(long &secDepuisMinuit) {
  if (!envoyer(F("AT+CCLK?"), PSTR("OK"), 2000)) return false;
  char *p = strchr(tampon, '"');
  if (!p) return false;
  int a, mo, j, h, mi, s;
  if (sscanf_P(p + 1, PSTR("%d/%d/%d,%d:%d:%d"), &a, &mo, &j, &h, &mi, &s) != 6) return false;
  if (a < 26 || a >= 70) return false;     // date par defaut (70/01/01 ou 80/01/06)
  secDepuisMinuit = h * SECONDES_PAR_HEURE + mi * 60L + s;
  return true;
}

#define EEPROM_ADDR_SYNC 950

int intervalleSyncHeures() {
  byte h = EEPROM.read(EEPROM_ADDR_SYNC);
  if (h >= 1 && h <= 24) return h;
  return SYNC_INTERVALLE_S / SECONDES_PAR_HEURE;   // jamais réglé : config.h
}

void reglerIntervalleSync(int heures) {
  EEPROM.update(EEPROM_ADDR_SYNC, heures);
  if (horlogeValide()) delaiAvantSync = heures * SECONDES_PAR_HEURE;
}

bool modemSynchroniserHeure() {
  bool ok = false;
  if (attendreReseau(30000)) {
    long sec;

    // 1. Heure donnée par le réseau : on attend jusqu'à environ 60 s
    for (int i = 0; i < 20 && !ok; i++) {
      if (lireHeureModem(sec)) {
        mettreHorlogeAJour(sec);
        ok = true;
      } else {
        delay(3000);
      }
    }

    // 2. Sinon NTP par internet (environ 1 ko)
    if (!ok) {
      envoyer(F("AT+CGDCONT=1,\"IP\",\"" MODEM_APN "\""), PSTR("OK"), 1000);
      if (envoyer(F("AT+CGACT=1,1"), PSTR("OK"), 10000)) {
        envoyer(F("AT+CNTP=\"pool.ntp.org\",4"), PSTR("OK"), 1000);
        if (envoyer(F("AT+CNTP"), PSTR("+CNTP: 0"), 15000) && lireHeureModem(sec)) {
          mettreHorlogeAJour(sec);
          ok = true;
        }
        envoyer(F("AT+CGACT=0,1"), PSTR("OK"), 5000);   // coupe la data
      }
    }
  }
  delaiAvantSync = ok ? SYNC_INTERVALLE_S : SYNC_RETRY_S;
  secondesDepuisSync = 0;
  return ok;
}

bool synchroniserHeure() {
  modemAllumer();
  bool heureRecue = modemSynchroniserHeure();
  commandesTraiter();
  modemEteindre();
  return heureRecue;
}

// --- Reception ---
// Lit une ligne terminee par '\n' (le reste d'une ligne trop longue est ignore)
static bool lireLigne(char *ligne, size_t taille, unsigned long timeoutMs) {
  size_t n = 0;
  unsigned long debut = millis();
  while (millis() - debut < timeoutMs) {
    if (!modem.available()) continue;
    char c = modem.read();
    if (c == '\n') { ligne[n] = '\0'; return true; }
    if (c != '\r' && n < taille - 1) ligne[n++] = c;
  }
  return false;
}

// Renvoie le premier SMS en memoire, false s'il n'y en a pas
bool modemLireSms(int &index, char *numero, size_t tailleNumero, char *texte, size_t tailleTexte) {
  envoyer(F("AT+CMGF=1"), PSTR("OK"), 1000);
  envoyer(F("AT+CSCS=\"GSM\""), PSTR("OK"), 1000);
  while (modem.available()) modem.read();
  modem.println(F("AT+CMGL=\"ALL\""));

  char ligne[80];
  bool trouve = false;
  while (lireLigne(ligne, sizeof(ligne), 3000)) {
    if (strcmp_P(ligne, PSTR("OK")) == 0 || strstr_P(ligne, PSTR("ERROR"))) break;
    if (trouve || strncmp_P(ligne, PSTR("+CMGL:"), 6) != 0) continue;

    // +CMGL: 1,"REC UNREAD","+336...",,"date"
    index = atoi(ligne + 6);
    char *p = strchr(ligne, ',');          // avant le statut
    if (p) p = strchr(p + 1, ',');         // avant le numero
    if (!p || p[1] != '"') continue;
    p += 2;
    size_t n = 0;
    while (*p && *p != '"' && n < tailleNumero - 1) numero[n++] = *p++;
    numero[n] = '\0';

    if (!lireLigne(texte, tailleTexte, 3000)) break;
    trouve = true;                         // on lit la suite jusqu'au OK
  }
  return trouve;
}

void modemSupprimerSms(int index) {
  while (modem.available()) modem.read();
  modem.print(F("AT+CMGD="));
  modem.println(index);
  attendre(PSTR("OK"), 5000);
}