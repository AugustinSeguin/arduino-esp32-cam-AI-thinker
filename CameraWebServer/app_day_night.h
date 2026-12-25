#ifndef APP_DAY_NIGHT_H
#define APP_DAY_NIGHT_H

// Réglage automatique jour / nuit du capteur (OV2640).
//
// Quand la lumière baisse, le capteur allonge d'abord sa pose puis augmente son gain : un gain bloqué
// au plafond « jour » signifie qu'il fait sombre. On passe alors en réglage « nuit » (gain jusqu'à
// 128x, pose longue, image éclaircie), et on revient au réglage « jour » quand le gain retombe très bas.
// Les deux seuils sont éloignés (hystérésis) et chaque bascule exige ~30 s de mesures concordantes :
// des phares de voiture ou une lampe allumée quelques secondes ne font pas basculer.
namespace DayNight {

// À appeler régulièrement (tâche de surveillance). Retourne true si le réglage vient de changer :
// la luminosité de l'image saute alors, l'appelant doit réinitialiser la détection de mouvement.
bool update();

bool isNight();

}  // namespace DayNight

#endif  // APP_DAY_NIGHT_H
