EnseaSH — Programmation système

Projet réalisé individuellement

**Dépôt public :** https://github.com/salmaajdak/enseash

## Objectif

Ce TP consiste à construire progressivement un mini-shell en C. Il lit des commandes, crée les processus nécessaires à leur exécution et affiche leur résultat de terminaison. Les questions successives ajoutent les arguments, les redirections, les tubes et l'exécution en arrière-plan.

## Environnement et organisation

Le projet a été utilisé sous Ubuntu 24.04 ARM64 dans une machine virtuelle UTM sur macOS. Un fichier source autonome est conservé par question : `q1.c` à `q9.c`. Chaque fichier contient sa propre fonction `main` et doit être compilé séparément.

Les noms des fonctions, variables et commentaires du code sont en anglais. Les entrées-sorties du shell utilisent `read` et `write`. La fonction `system` et la fonction `printf` ne sont pas utilisées. Les opérations sur les chaînes emploient des fonctions bornées comme `strnlen` et `strncmp`, ou un parcours explicite des caractères.
