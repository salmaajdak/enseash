EnseaSH — Programmation système

Salma Ajdakar

Projet réalisé individuellement

**Dépôt public :** https://github.com/salmaajdak/enseash

## Objectif

Ce TP consiste à construire progressivement un mini-shell en C. Il lit des commandes, crée les processus nécessaires à leur exécution et affiche leur résultat de terminaison. Les questions successives ajoutent les arguments, les redirections, les tubes et l'exécution en arrière-plan.

## Environnement et organisation

Le projet a été utilisé sous Ubuntu 24.04 ARM64 dans une machine virtuelle UTM sur macOS. Un fichier source autonome est conservé par question : `q1.c` à `q9.c`. Chaque fichier contient sa propre fonction `main` et doit être compilé séparément.

Les noms des fonctions, variables et commentaires du code sont en anglais. Les entrées-sorties du shell utilisent `read` et `write`. La fonction `system` et la fonction `printf` ne sont pas utilisées. Les opérations sur les chaînes emploient des fonctions bornées comme `strnlen` et `strncmp` ou un parcours explicite des caractères.

Compilation et utilisation

Depuis le dossier du dépôt :

```bash
gcc -Wall -Wextra -Werror q9.c -o q9
./q9
```

Pour tester une autre étape remplacer `9` par le numéro de la question souhaitée. Par exemple :

```bash
gcc -Wall -Wextra -Werror q5.c -o q5
./q5
```

Il ne faut pas compiler tous les fichiers ensemble car chacun possède son propre `main`.

## Q1 

Le programme affiche le message de bienvenue et le prompt `enseash %`. Ce prompt indique que le shell attend une commande. La fonction d'affichage utilise `write` et tient compte des écritures partielles et des interruptions `EINTR`.

## Q2 

La boucle principale lit une ligne avec `read` ajoute le caractère de fin de chaîne `\0` puis crée un processus fils avec `fork`. Le child exécute la commande avec `execlp` qui recherche le programme dans le `PATH`. Le parent attend sa terminaison avec `waitpid` puis affiche un nouveau prompt.

Une commande inconnue produit un message d'erreur. L'échec d'une commande ne termine pas le shell.

## Q3

La commande `exit` est reconnue dans le processus parent et termine la boucle. Ctrl+D sur une ligne vide provoque une fin d'entrée  `read` renvoie alors zéro. Le shell affiche `Bye bye...` avant de se terminer.

Ctrl+D représente bien une fin d'entrée donc il ne s'agit pas d'un signal comme Ctrl+C.

## Q4 

L'état fourni par `waitpid` est décodé avec les macros suivantes :

- `WIFEXITED` indique une terminaison normale et `WEXITSTATUS` donne le code de retour
- `WIFSIGNALED` indique une terminaison par signal et `WTERMSIG` donne son numéro

Le prompt affiche par exemple `enseash [exit:0] %` ou `enseash [sign:2] %`. Le parent ignore `SIGINT` pour rester actif après Ctrl+C et le child rétablit le comportement par défaut avant l'exécution de la commande.

## Q5 

Deux appels à `clock_gettime` avec `CLOCK_MONOTONIC` encadrent la création du child et l'attente de sa terminaison. La différence est convertie en ms et ajoutée au prompt :

```text
enseash [exit:0|10ms] %
```

La durée comprend l'exécution ainsi que les opérations de création et d'attente du processus. Elle ne comprend pas le temps passé à saisir la commande. Une commande rapide peut afficher `0ms` en raison de la conversion en ms.

## Q6 

La ligne est découpée en mots séparés par des espaces ou des tabulations. Les pointeurs vers ces mots sont placés dans un tableau terminé par `NULL` attendu par `execvp`.

Pour `ls -l /tmp` le tableau contient `"ls"`, `"-l"`, `"/tmp"` puis `NULL`. Le premier élément désigne le programme et les éléments suivants sont ses arguments. Le child utilise `execvp` à la place de `execlp` pour transmettre ce tableau.

## Q7 

Le shell repère `<` et `>` et récupère le nom du fichier et retire ces éléments des arguments transmis au programme.

```text
ls > filelist.txt
wc -l < filelist.txt
```

Pour `<`, `open` ouvre le fichier avec `O_RDONLY` puis `dup2` le branche sur l'entrée standard. Pour `>` le fichier est ouvert avec `O_WRONLY | O_CREAT | O_TRUNC` puis branché sur la sortie standard. Un fichier de sortie existant est donc vidé avant l'exécution de la commande.

Les permissions de création demandées sont `0644` ajustées par le masque de permissions du système. Après duplication le descripteur temporaire est fermé. Les redirections sont appliquées uniquement dans le child afin de préserver les entrées-sorties du shell parent.

Le test réalisé dans Ubuntu a produit `13` avec `wc -l < filelist.txt` correspondant au contenu du fichier à ce moment-là.

## Q8 

L'opérateur `|` relie la sortie d'une commande à l'entrée de la suivante :

```text
ls | wc -l
echo bonjour | cat
ls | wc -l > nombre.txt
cat nombre.txt
```

Un tube est créé avec `pipe` entre chaque paire de commandes. Un child est lancé par commande. Chaque child utilise `dup2` pour connecter son entrée au tube précédent et sa sortie au tube suivant puis appelle `execvp`.

Tous les childs sont créés avant de les attendre car attendre le producteur avant de lancer le consommateur pourrait bloquer lorsque le tube est plein. Le parent et les childs ferment les extrémités inutilisées notamment pour permettre aux lecteurs de recevoir une fin de fichier.

Le parent attend tous les childs. Le statut affiché est celui de la dernière commande du tube et la durée couvre l'ensemble du pipeline. Les redirections explicites vers un fichier sont appliquées après les connexions aux tubes et prennent donc priorité pour le flux concerné.

Dans Ubuntu `echo bonjour | cat` a affiché `bonjour` et `ls | wc -l` a affiché `15`. Le test avec `nombre.txt` a ensuite été confirmé comme fonctionnel. Le nombre varie selon le contenu du dossier bien sur ainsi que créer un fichier de sortie avant `ls` peut ajouter une entrée à sa liste.

## Q9 

Un `&` placé à la fin de la ligne demande une exécution en arrière-plan :

```text
sleep 2 &
```

Le shell affiche un numéro de job et un PID puis rend le prompt sans attendre la fin du programme. Une entrée de la table des jobs regroupe les PID du pipeline, son texte, le nombre de child restants et le statut de la dernière commande et les informations de temps.

Tests confirmés dans Ubuntu : `sleep 2 &` a rendu le prompt immédiatement puis a annoncé sa fin avec `exit:0` un temps écoulé de `2025ms` et un temps CPU de `10ms`. Le pipeline `echo bonjour | cat > test_background.txt &` a également terminé avec `exit:0`. `cat test_background.txt` a ensuite affiché `bonjour`. Les durées varient selon la machine et la charge du système.

Les childs terminés sont collectés avec `wait4` et l'option `WNOHANG`. Un retour nul signifie que le processus est encore actif, le shell peut continuer sans attendre. Lorsqu'un job est terminé son message `Ended` est affiché et son entrée est libérée. 

`poll` permet de surveiller l'entrée du terminal tout en vérifiant les jobs à intervalles de 20 ms. Les notifications peuvent donc apparaître sans nouvelle pression sur Entrée. Les jobs sont aussi suivis pendant l'exécution d'une commande au premier plan.

### Mesures de temps

Deux mesures sont distinguées :

- Le temps écoulé est mesuré avec `CLOCK_MONOTONIC`, du lancement à la détection de la terminaison et affiché dans le prompt
- Le temps CPU provient de `wait4` par addition des temps utilisateur `ru_utime` et système `ru_stime` de chaque child du pipeline et apparaît dans la notification `CPU`

Un `sleep 2` a donc un temps écoulé proche de deux secondes et un temps CPU faible. La conversion en ms entières peut afficher `CPU: 0ms`. Le temps écoulé reste approximatif car  il inclut le délai de détection par la boucle de surveillance normalement de l'ordre de 20 ms hors retards d'ordonnancement.

### Gestion de l'entrée et des signaux

Le premier programme d'un pipeline en arrière-plan lit `/dev/null` si aucune redirection d'entrée n'est donnée. Il ne peut ainsi pas consommer les commandes destinées au shell. Une redirection explicite avec `<` reste utilisable.

Les childs en arrière-plan changent de groupe de processus pour ne pas recevoir le Ctrl+C envoyé au groupe du terminal. Cela ne propose pas de commandes `fg` `bg` ou de gestion complète des jobs interactifs. `exit` et Ctrl+D quittent sans attendre ni arrêter les jobs encore actifs.


## Bilan

Le projet met en pratique la création et le remplacement de processus, la récupération de leurs états, la manipulation des descripteurs de fichiers et la communication par tubes. La dernière étape dissocie le lancement d'un programme et l'attente de sa terminaison tout en conservant le suivi des processus childs et de leurs temps CPU.
