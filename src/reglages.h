#pragma once
#include <Arduino.h>

int heureEnvoi();                     // heure du rapport quotidien (1 a 23)
void reglerHeureEnvoi(int heure);
int seuilAlerteG();                   // variation qui declenche une alerte, en grammes
void reglerSeuilAlerte(int grammes);
void mettreEnPause(int heures);       // -1 = jusqu'a REPRISE, 0 = reprise
bool alertesEnPause();
void reglagesAjouterSecondes(unsigned long s);   // decompte de la pause