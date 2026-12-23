#pragma once
#include <Arduino.h>

void modemAllumer();
void modemEteindre();
bool synchroniserHeure();
bool modemSynchroniserHeure();        // modem allumé requis, renvoie true si NTP ok
void horlogeAjouterSecondes(unsigned long s);  // à appeler après chaque sommeil
bool horlogeValide();                 // false tant qu'aucune synchro n'a réussi
long horlogeSecondesDepuisMinuit();
bool horlogeSynchroNecessaire();      // true si l'heure est inconnue ou trop ancienne
bool modemOuvrirSms();                                    // allume, attend le réseau, mode texte
bool modemEnvoyerSms(const char *numero, const char *salut, const char *prenom, const char *texte);
void modemFermerSms();                                    // éteint
bool modemLireSms(int &index, char *numero, size_t tailleNumero, char *texte, size_t tailleTexte);
void modemSupprimerSms(int index);
int modemSignal();   // dernier signal lu (0 à 31), -1 = inconnu
int intervalleSyncHeures();
void reglerIntervalleSync(int heures);   // 1 à 24