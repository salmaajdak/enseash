# EnseaSH — Programmation système

**Auteure :** Salma Ajdakar  
**Réalisation :** individuelle  

## Objectif du TP

L'objectif est de développer progressivement un mini-shell en C sous Linux. Il affiche un prompt, lit les commandes, lance les programmes et récupère leurs résultats. Les étapes suivantes ajoutent les arguments, les redirections, les tubes et l'exécution en arrière-plan.

## Environnement et organisation

Le projet a été utilisé sous Ubuntu 24.04 ARM64 dans une machine virtuelle UTM sur macOS.

Chaque question possède son propre dossier :

```text
enseash/
├── README.md
├── question1/
│   ├── main.c
│   ├── shell.c
│   └── shell.h
├── question2/
│   ├── main.c
│   ├── shell.c
│   └── shell.h
├── ...
└── question9/
    ├── main.c
    ├── shell.c
    └── shell.h
```


- `main.c` contient le point d'entrée et la boucle principale lorsqu'elle est nécessaire
- `shell.c` contient les fonctions d'affichage, de lecture, d'analyse et d'exécution utilisées par la question
- `shell.h` regroupe les déclarations des fonctions, les constantes et les structures partagées

Les fichiers `.c` incluent `shell.h`. Les versions initiales `q1.c` à `q9.c` sont également conservées à la racine pour garder les étapes précédentes du travail.

## Compilation et lancement

Depuis la racine du dépôt pour la dernière question :

```bash
gcc -Wall -Wextra -Werror question9/main.c question9/shell.c -o question9/enseash
./question9/enseash
```

Pour une autre question remplacer le numéro dans les chemins. Par exemple :

```bash
gcc -Wall -Wextra -Werror question5/main.c question5/shell.c -o question5/enseash
./question5/enseash
```

Les deux fichiers `.c` d'une même question se compilent ensemble. Le fichier `.h` est inclus par les sources donc il ne se compile pas comme un programme séparé. Les questions doivent être compilées séparément car chacune possède sa propre fonction `main`.

## Q1 — Accueil et prompt

Le programme affiche un message de bienvenue et le prompt `enseash %` puis se termine. La fonction `display` utilise `write` et gère les écritures partielles ainsi que les interruptions `EINTR`.

Le retour immédiat au terminal Ubuntu est normal à cette première étape : la boucle de lecture n'est pas encore présente.

## Q2 — Lecture et exécution d'une commande simple

La boucle principale affiche le prompt, lit une ligne avec `read` puis crée un processus fils avec `fork`. Le child utilise `execlp` pour exécuter une commande sans argument, recherchée dans le `PATH`.

Le parent attend sa terminaison avec `waitpid` puis affiche un nouveau prompt. Les lignes vides sont ignorées et une commande inconnue produit un message d'erreur.

Les tests avec `pwd` et `ls` ont montré que le résultat s'affiche et que le prompt revient après chaque commande. Ctrl+D sur une ligne vide permet de terminer la lecture.

## Q3 — Sortie avec exit et Ctrl+D

La commande exacte `exit` est reconnue dans le processus parent avec `strncmp`. La comparaison inclut le caractère de fin de chaîne pour distinguer `exit` de `exitabc`.

Ctrl+D sur une ligne vide provoque une fin d'entrée et `read` renvoie zéro. Dans les deux cas le shell termine sa boucle et affiche `Bye bye...`.

Ctrl+D représente bien une fin d'entrée  alors que Ctrl+C envoie un signal.

## Q4 — Code de retour et signal

L'état fourni par `waitpid` est décodé avant de construire le prompt :

- `WIFEXITED` et `WEXITSTATUS` permettent d'afficher le code de retour
- `WIFSIGNALED` et `WTERMSIG` permettent d'afficher le signal responsable de la terminaison

Exemples :

```text
enseash % true
enseash [exit:0] % false
enseash [exit:1] %
```

Le parent ignore `SIGINT` pour rester actif après Ctrl+C. Le child rétablit le comportement par défaut avant d'exécuter la commande. `cat` interrompu avec Ctrl+C produit `sign:2`. Une terminaison avec `kill -9 PID` produit `sign:9`.

## Q5 — Durée d'exécution

Deux appels à `clock_gettime` avec `CLOCK_MONOTONIC` encadrent la création du child et l'attente de sa terminaison. La différence est convertie en ms et ajoutée au prompt :

```text
enseash [exit:0|10ms] %
```

La mesure comprend l'exécution ainsi que les opérations de création et d'attente du processus. Elle ne comprend pas le temps de saisie précédant le lancement de la commande. Une commande rapide peut afficher `0ms` après conversion en ms entières.

## Q6 — Commandes avec arguments

La ligne est découpée en mots séparés par des espaces ou des tabulations. Les pointeurs vers ces mots sont placés dans un tableau terminé par `NULL` transmis à `execvp`.

Pour `ls -l /tmp`, le tableau contient :

```text
arguments[0] = "ls"
arguments[1] = "-l"
arguments[2] = "/tmp"
arguments[3] = NULL
```

Le premier élément désigne le programme et les suivants sont ses arguments. Cette étape permet notamment d'exécuter `ls -l`, `hostname -i` et `sleep 1`.

## Q7 — Redirections d'entrée et de sortie

Le shell repère `<` et `>` récupère le nom du fichier et retire ces éléments des arguments transmis au programme.

```text
ls > filelist.txt
cat filelist.txt
wc -l < filelist.txt
```

Pour `<`, `open` ouvre le fichier avec `O_RDONLY` puis `dup2` le branche sur l'entrée standard. Pour `>` le fichier est ouvert avec `O_WRONLY | O_CREAT | O_TRUNC` puis branché sur la sortie standard. Un fichier de sortie existant est donc vidé avant l'exécution.

Les permissions de création demandées sont `0644` ajustées par le masque de permissions du système. Après duplication le descripteur temporaire est fermé. Les redirections sont appliquées uniquement dans le child afin de préserver les entrées-sorties du parent.

Les tests ont permis de créer `filelist.txt` d'afficher son contenu et de compter ses lignes. Le nombre varie avec le contenu du dossier.

## Q8 — Tubes entre commandes

L'opérateur `|` relie la sortie d'une commande à l'entrée de la suivante :

```text
echo bonjour | cat
ls | wc -l
```

Un tube est créé avec `pipe` entre chaque paire de commandes. Un child est lancé par commande et utilise `dup2` pour connecter ses flux au tube précédent ou suivant.

Tous les childs sont créés avant de les attendre : attendre le producteur avant de lancer le consommateur pourrait bloquer lorsque le tube est plein. Le parent et les childs ferment les extrémités inutilisées pour permettre notamment la réception de la fin de fichier.

Le parent attend tous les childs. Le statut affiché est celui de la dernière commande du pipeline et la durée couvre l'ensemble de son exécution. Les redirections explicites vers un fichier prennent priorité sur les connexions aux tubes pour le flux concerné.

`echo bonjour | cat` a affiché `bonjour`. Un tube combiné à une redirection a également permis d'enregistrer un résultat dans un fichier puis de le relire avec `cat`.

## Q9 — Exécution en arrière-plan

Un `&` placé à la fin de la ligne demande une exécution en arrière-plan :

```text
sleep 2 &
```

Le shell affiche un numéro de job et un PID puis rend le prompt immédiatement. Une structure `job` regroupe les PID du pipeline son texte le nombre de fils restants le statut de la dernière commande et les informations de temps.

Les childs terminés sont collectés avec `wait4` et l'option `WNOHANG`. Un retour nul signifie que le processus est encore actif : le shell peut continuer sans attendre. Lorsqu'un job est terminé son message `Ended` est affiché et son entrée est libérée.

`poll` permet de surveiller l'entrée du terminal tout en vérifiant les jobs à intervalles de 20 ms. Les notifications peuvent apparaître sans appuyer à nouveau sur Entrée. Les jobs sont aussi suivis pendant l'exécution d'une commande au premier plan.

Deux mesures sont distinguées :

- Le temps écoulé utilise `CLOCK_MONOTONIC`, du lancement à la détection de la terminaison, et apparaît dans le prompt
- Le temps CPU provient de `wait4` par addition des temps utilisateur `ru_utime` et système `ru_stime` des childs du pipeline et apparaît dans la notification `CPU`

Exemple obtenu lors des essais sous Ubuntu :

```text
[3]+ Ended: sleep 2 &
CPU: 10ms
enseash [exit:0|2025ms] %
```

Un `sleep 2` dure donc environ deux secondes tout en consommant peu de CPU. Le temps écoulé reste approximatif et il inclut le délai de détection par la boucle de surveillance et les retards éventuels d'ordonnancement.

Le test suivant a également fonctionné :

```text
echo bonjour | cat > test_background.txt &
cat test_background.txt
bonjour
```

La lecture avec `cat` a été réalisée après la notification de fin du job.

Le premier programme d'un pipeline en arrière-plan lit `/dev/null` lorsqu'aucune redirection d'entrée n'est donnée afin de ne pas consommer les commandes destinées au shell. Les childs en arrière-plan changent de groupe de processus pour ne pas recevoir le Ctrl+C envoyé au groupe du terminal.


## Bilan

Ce TP met en pratique la création et le remplacement de processus, la récupération de leurs états, la mesure des temps et la manipulation des descripteurs de fichiers et la communication par tubes. La dernière étape dissocie le lancement d'un programme et l'attente de sa terminaison tout en conservant le suivi des processus childs.
