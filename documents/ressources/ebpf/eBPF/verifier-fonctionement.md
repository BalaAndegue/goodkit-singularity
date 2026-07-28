
# passe 1:  CFG controle graph

traverser du graph en profondeur pour verifier:

- tout les noeud son atteignable
- chaque branche doit ce finire par un jump ou un EXIT
- pas de boucle infinie (etudier plus tard)

## state pruning

on place des checkpoint au intersection. ces checkpoint sont utiliser pour dédupliquer des état devant être maintenue par le verifier l'ors de l'execution symbolique

[bug abuse](https://bughunters.google.com/blog/6303226026131456/a-deep-dive-into-cve-2023-2163-how-we-found-and-fixed-an-ebpf-linux-kernel-vulnerability)
[doc](https://docs.kernel.org/bpf/verifier.html#pruning)
# passe 2: symbolic execution
on va executer les symbole 1 a un est sauvegarder l'état est vérifier la coérance

### état
- registre 
	- type scalaire 
		- check les possible overload pour aider les choix des embranchement 
	- pointer
		- object de-reférancer son type est taille
- prune point
	- quelle registre est utiliser/inutiliser
	- si utiliser et scalar la valeur utiliser pour la déduplication d'état
- track des ressource pour la désalocation 
	- région mémoir alouer
	- ref counter
	- spinlock (one max iirc)
	- kernel object
- allignement mémoir
### simulation
vérifie la cohérance des type utiliser
- arithmetique
- load store
- valeur tracking
- valeur min max
	- determine avec des masque est op les valeur possible pour dedupliquer
- [ ] conditional jump
- fonction call
	- check l'utilisation des registre pour save stack


ya la notion de préscision ou on peut marquer des variable qu'il faut tracker

je crois que plus on fait d'opération sur un registre plus on "réduit" les valeur possible sur celuit cis (mais les registre peuve overload ... donc chelou)

donc quand on acheve une certaine prescision de facto on valide des condition de boucle est on peut passer plus loin

#### boucle
- boucle borner
	- on déroule la boucle j'usqua passer la condition ou avoir atein la limite de complexiter
- boucle non borner
	- ces quand elle utilise un itérateur si ces un iterateur helper on sais qu'il finit/valide
	- il faut que la loop converge apres une complexiter { NON ? est on peut utiliser les prune state pour fusioner les état de sortie de loop pour pas avoir a les trimbarler}
si j'ai une boucle est un if dedans que je connais pas est le if a 1/2 de dire oui allor il va déplier 0 ou 1 mais il peut tomber dans un monde avec que des 0 et le programe est taguer invalide ? ==> PAGE 13 CHECK
- explosion
	- faire des branche dans la loop est expodentielemnt couteux

ressource management en regardant les allocation est desalocation d'object 

## Pass 3: Optimization

