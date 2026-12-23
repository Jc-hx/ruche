#pragma once
#include <Arduino.h>

#define TAILLE_NUMERO 16
#define TAILLE_PRENOM 11           // 10 lettres + fin

struct Utilisateur {
  char numero[TAILLE_NUMERO];
  char prenom[TAILLE_PRENOM];
};

bool envoyerATous(const char *texte);

// i = 0, 1, 2... : d'abord les admins (secrets.h), puis les ajoutes. false apres le dernier
bool lireUtilisateur(int i, Utilisateur &u);
int chercherUtilisateur(const char *numero);   // -1 si inconnu
bool estAdmin(int i);
const __FlashStringHelper *ajouterUtilisateur(const char *numero, const char *prenom);  // renvoie la reponse
bool supprimerUtilisateur(const char *numero);