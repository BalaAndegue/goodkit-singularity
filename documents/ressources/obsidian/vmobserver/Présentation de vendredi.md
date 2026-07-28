1) présenter l'idée du framework à quoi précisément est-il supposé servir :
	1) le framework permet de créer des machines virtuelles d'observation; 
	2) il fournit une manière standardisée et sécurisée de faire de l'observation de machines virtuelles. 
2) Se positionner selon quoi le but n'est pas de designer un observeur mais de standardiser la création d'observeurs et donc que l'évalation du framewørk se déterminera sur certains critères que les observeurs qu'il permet de créer doivent vérifier : 
	1) permet de créer un observeur viable (qui permet effectivement de faire de l'observation)
	2) la capacité à combler le gap sémantique
	3) la comparaison aux observeurs pour des use cases particuliers dans l'état de l'art. en termes de performance et de dégradation de performaces de la cible
	4) l'utilisation des ressources des observeurs
3) Présenter la sortie la VM de sortie etses caractéristiques :
	4) comme mentionnée précédemment, l'observeur de sortie est une machine virtuelle, ou plus précisément, un binaire exécutable dans un environnement virtualisé. les caractéristiques de cet observeur sont les suivantes : 
		1) flexibilité : il doit pouvoir être conçu pour observer n'importe quoi si tant est que cette chose est observable. et même combiner des observables pour pouvoir faire des analyses poussées.
		2) il doit pouvoir être isolé du guest et de la VMM.
		3) il doit être léger (peu gourmand en ressources, mémoire, CPU)
		4) la libObserveur bénéficiera d'une interface de programmation unifiée pour que le développeur n'ait pas à se soucier (s'il n'a pas l'expertise) des fonctionnalités d'un hyperviseur donné. par exemple. l'API se chargera en fonction des configurations de l'environnement, d'appeller les bonnes fonctions. toutefois, il sera aussi possible d'accéder aux fonctions spécifiques pour les VMMs, et hyperviseurs données. Cette remarque est valable aussi pour les systèmes d'exploitations de ma cible (sur les éléments applicables).
		5) Un observeur doit pouvoir être accessible (par console)
		6) Un observeur doit avoir le choix pour la journalisation. (réseau, disque, mémoire).
4) Présenter les différents observables
5) présenter les configurations nécéssaires :
	1) les configurations nécéssaires à l'execution de l'observeur : 
		1) l'hyperiseur et sa version
		2) la VMM et sa version
		3) le guest OS et sa version : 
			1) sa version de noyau pour Linux
			2) son numéro de build pour windows
		4) pour des observables spécifiques: préciser si on veut faire du recording (par defaut) ou si on veut un accès complet (si applicable); Ceci est fait dans le code de l'observeur. le principe est similaire à mmap, avec les flags lorsqu'on veut avoir accès à une ressource. Un intérêt de ces précisions est qu'il peut avoir plusieurs observeurs dans le même système et ça permet de maintenir une certaine cohérence. 
		5) le niveau de dégradation de performances toléré pour la machine cible. (en pourcentage)
6) présenter l'architecture logicielle macro 
7) détailler pour chaque point de l'architecture macro : 
	1) à quoi sert ce point 
	2) pourquoi ce point est-il utile ?
		1) typiquement pour le choix de l'unikernel au lieu d'un linux classique, je dirais que linux est plus gournand en ressources. La machine d'observation a pour but d'être la plus minimaliste possible. l'unikernel permet de réduire l'empreinte mémoire, et l'utilisation du processeur engendré. 
		2) Toujours pour lui, le fait d'utiliser un linux voudrait dire que l'observation se ferait soit dans le userspace de l'observeur : ce qui ne fait pas sens au niveau performance car tout se ferait à coups de syscalls ou comme un module noyau, ce qui nous redirige vers la machine vers l'option d'unikernel pour pouvoir faire un code d'observation avec un unikernel modulable selon la façon dont l'observeur est développé. 
		3) L'unikernel apporte la flexibilité nécéssaire pour pouvoir agir les différents observables. 
		4) La philosophie de l'unikernel se prête bien aux tâches auxiliaires comme les tâches d'observation pour leur caractère single application. 
8) Présenter le workflow du framework
9) discuter de la suite.
	1) Un challenge :  repartir de zéro? l'idée de l'unikernel ici est d'éviter non plus de repartir de zéro car il y a beaucoup d'implémentations qui sont déjà faites et qui sont ultra optimisées dans le noyau de Linux. 
		1) Le travail sur UKL (Unikernel Linux a pour but de...) et permet de remplacer les syscalls par des appels de fonctions. c'est utile pour la réutilisation du noyau linux. On peut imaginer repartir de ce travail pour obtenir un noyau linux allégé et ne contenant que les modules utiles du noyau linux et les conserver pour notre usage. 

# Liste des observables : 

vCPUs
1) registres (généraux, de contrôle etc)
3) caches L1, et autres
4) TLB (différents niveaux)

KVM

5) EPT
6) VMCS
7) structures de vCPUs dont les registres sont accessibles par ioctl dans la VMM
8) 
VMM

5) traffic réseau (les paquets qui transitent en entrée et sortie)
6) traffic sur disques et autres periphériques
7) certains vmexits qui ne sont pas directements gérés par KVM (ceux qui sont gérés par KVM sont liés à la gestion mémoire)

guest RAM

6) FS en mémoire 
7) table des processus 
8) tables des pages 
9) structures de processus (task_struct)
10) file d'attente des processus
11) table des fichiers ouverts
12) table des inodes
13) page cache
14) table des sockets
15) structure de la PCB
16) table des fichiers speciaux (/dev)
17) tables des liens symboliques 
18) d'autres?

Host : 
19) sched-in sched-out des vcpus de la cible
20) sched-in sched-out des threads io de la VMM 
21) table de pages de la VMM

Operations de recherche prévues : 
- Pour ce qui est des observables provenant des hyperviseurs, je vais regarder le xenAccess project et libVMI pour voir ce qui est fourni comme observable via l'API et voir si ça peut être utile. 

Questions : comment réutiliser le papier de QEMU, car leur but est vraiment d'analyser les syscalls pour pouvoir faire une analyse des abstractions (les fichiers etc.) par exemple ayant un accès à la mémoire du guest, peut-être qu'une correlation peut-être faite.

# Liste des exit-reasons gérés pour le prototype : 
mettre la liste pour firecracker ça sera utile ça sera VMM-dependant

# Décrire le layout de la mémoire de l'observeur

- mémoire du bootloader
- memoire allouée pour les allocations spéciales
- mémoire de l'observeur  (déterminé à partir du ELF fourni + la mémoire souhaitée pour l'allocation par le développeur)
- memoire du guest mappé. 


---------------------------------------------

explanations of some :

Tables de pages : Les tables de pages sont des structures de données utilisées par un système de mémoire virtuelle pour stocker les correspondances entre les adresses virtuelles et les adresses physiques1. Elles sont stockées en mémoire RAM2.

Structures de processus : Chaque processus a une structure associée qui contient des informations telles que l’identifiant du processus (PID), l’identifiant du parent (PPID), l’état du processus, les registres du processeur, l’espace d’adressage, etc3.

File d’attente de processus : Les processus en attente d’exécution sont gérés à l’aide de files d’attente. Ces files d’attente sont des structures de données en mémoire qui contiennent des références aux processus en attente4.

Tables de fichiers ouverts : Chaque processus a sa propre table de descripteurs de fichiers. Un descripteur de fichier est un index d’une entrée dans cette table, qui contient les détails de tous les fichiers ouverts par le processus56.

Tables d’inodes : Les inodes sont des structures de données qui contiennent des métadonnées sur les fichiers stockés. Chaque fichier a un seul inode, même s’il peut avoir plusieurs noms78.

Page cache : page cache

Table des sockets : Je n’ai pas trouvé d’informations précises sur la représentation en mémoire physique de la table des sockets dans un système Linux.

Table des descripteurs de fichiers : La table des descripteurs de fichiers est une structure de données en mémoire qui contient les détails de tous les fichiers ouverts par un processus56.

Structure de la pile d’exécution : Je n’ai pas trouvé d’informations précises sur la représentation en mémoire physique de la structure de la pile d’exécution dans un système Linux.

Table des fichiers spéciaux : Les fichiers spéciaux sont représentés par des inodes, tout comme les fichiers ordinaires. Ils sont utilisés pour représenter les périphériques et autres ressources du système10.

Table des liens symboliques : Les liens symboliques sont représentés par des inodes, tout comme les fichiers ordinaires. Un lien symbolique est un type spécial de fichier qui contient un chemin d’accès à un autre fichier ou répertoire11.

# explication des modules : 

Je vois, d'une façon généerale ça colle plutôt bien avec la vision que j'ai du framework. D'un point de vue architectural, je pensais comme au départ à une libOS. Dans ce message appellons là libObserver. L'idée est donc que le developpeur d'observeur utilise cette libOS et à terme produit un flat binary qui sera chargé dans l'espace mémoire dédié à l'observeur, comme on chargerait le noyau pour une machine virtuelle classique. La recette sera toutefois différente. Après avoir discuté avec Yves, j'ai vu que pour faire fonctionner son système, il a dû faire une configuration spécifique pour les registres au démarrage du système, la GDT pour la description des grandes sections mémoire etc. J'ai donc pensé à un système pareil. une configuration matérielle qui sera taillée pour le binaire qui sera fourni.

--------En pratique comment j'envisage le développement de l'observer-------- Le developpeur fournit en réalité un code qui fait appel aux différents modules développés dans la libObserver (décris ci-dessous). Son code est ensuite greffé dans un code plus grand. de sorte que le code ressemble à ceci :

- Observer boot and config
- Observation entry point
- Free buffers + Read logs + shutdown

Dans ce code, le développeur ne fournit ainsi que le code d'observation.

---------Des modules de la LibObserver------------- Les modules de la libObserver sont pensés pour être flexibles. Ils doivent servir d'outils de base pour permettre une grande liberté dans l'observation. Les modules étants développés par nous, fourniront directement les mécanismes de sécurité nécéssaires puisqu'on ne peut pas faire confiance au développeur de l'observeur. Par exemple, si on doit lire une structure critique, la libObserver se chargera elle même de fournir la structure en lecture seule à l'observeur pour qu'il ne puisse pas l'alterer. Les modules envisagés pour l'instant comme faisant partie de l'observeur sont : **Bootloader** : Il n'est pas accessible pour le developpeur. Il est utilisé pour démarrer et faire les configurations nécessaires pour démarrer l'observation.

**Core utilities** Contient des outils pour requêter auprès de la VMM en utilisant des évènements. **System** est utilisé pour tout ce qui est fonction système et qui permet à la libOS de fonctionner sans avoir besoin d'être liée à un autre OS. elle permet notamment de gérer les exceptions, de gerer la connexion à l'observeur. 

**Interrupt handler** Les autres modules se connectent à lui pour pouvoir recevoir les interruptions et les traiter comme il faut. 

**Memory tools** Utilisé pour la gestion de la mémoire (allocation, flagging, lecture, écriture, recherche, traduction d'adresses...); c'est aussi lui qui se chargera de distinguer dans l'observeur la mémoire de l'observeur et celle de la VM. **Logging** Utilisé pour écrire les logs de l'observeur dans la mémoire dans un premier temps; et dans une version avancée, sur le disque ou via le réseau.

**MMIO base** utilisé pour écrire / lire les configurations des périphériques IO rattachés par MMIO. **Device base** Utilisé pour l'observation des périphériques virtio. Il permet d'observer les évènements virtio et d'autres choses liées à l'observation des périphériques . 

**vCPU registers** petit module lié à l'observation de l'état des registres des vCPUs de la machine cible. et **KVM related** Après t'avoir lu, je pense que c'est mieux d'avoir un nom plus générique comme hypervisor related. Il est utile pour lire des informations sur la VM qui sont manipulées dans l'hyperviseur.

Je n'ai pas encore mis de module pour l'écriture sur disque/réseau parce que dans un premier temps je pensais à écrire sur la mémoire.

La LibOsbserver étant une libOS, rend le système assez léger et devra intégrer aussi des mécanismes pour ne pas avoir à faire d'appel système pour des opérations comme l'affichage, l'écriture sur périphériques. Elle permet aussi d'avoir une maitrise de l'observeur malgré que le procéssus d'observation en lui même soit une boite noire.

-----------Du côté de la VMM------------

le module **Core utilities** de l'observeur configure un moyen de communication évènementiel avec la VMM. J'envisage un gestionnaire d'évènement, qui sera le point de départ pour toutes les opérations VMM de l'observeur. Un mécanisme similaire à virtio (sur l'usage de ring buffers et d'ioeventfd pour la communication).

# confrontation 

Si j'essaie de confronter les deux visions, en plus de ce que j'ai écris je proposerais donc ceci : 
1) Il faudrait penser à développer un moniteur+ limiteur de ressources pour l'observeur car étant auxiliaire, il ne doit pas entraver l'execution de la cible. 
2) Le moniteur de 1) doit pouvoir garantir un taux maximal de dégradation de performance, celui que le développeur aura décidé
3) L'utilisation maximale de mémoire de l'observeur doit être configurable. Il n'a pas des ressources infinies et doit utiliser une mémoire minimale
4) Une VM peut avoir plusieurs observeurs.
5) Les éléments de sécurité sont directement intégrés dans les modules d'observation, pour des raisons de TCB. 
6) Pour chacun des éléments observables, il faudra définir un ensemble clair d'opérations de bases possibles dessus, et donner le choix de ces opérations à l'observeur. 
7) utiliser le système de métrique de Firecracker pour les statistiques; S'inspirer du rate limiter pour pouvoir créer le moniteur de 1)
8) La nature et la version de l'hyperviseur, de la VMM, de l'OS cible influencera nécéssairement la façon d'observer. Il faudra donc probablement penser l'architecture en tenant compte de toutes ces choses. 
9) Permettre à l'observeur de requêter la liste des éléments observables, d'observer un ou plusieurs de ces éléments, 
10) pour pouvoir permettre une observation évènementielle, utiliser un langage comme Rust pour la LibObserver.
11) permettre le logging sur disque/réseau
12) Permettre la connexion à l'observeur.
13) permettre le hook de diverses choses. (pour la VMM je pense juste au moyen standard pour la VM de communiquer avec la VMM, les events; pour l'hyperviseur et l'hôte, on peut faire du hook, mais il faudra que je me documente pour voir quelles sont les meilleures approches en terme de performance et de sécurité pour communiquer avec ces entités.

Questions : 
1) J'ai pour l'instant du mal à percevoir quels sont les éléments observables qui sont dans le host OS et sur la hardware. Mais comme tu dis, pour l'hôte, on pourra probablement utiliser BPF pour arriver à nos fins. 
