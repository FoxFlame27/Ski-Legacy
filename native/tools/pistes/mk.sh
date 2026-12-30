# mk.sh: builds ground.cpp against the objects of a finished native build -> native/build/pistes/ground
cd "$(dirname "$0")/../../.." || exit 1
W=${PISTES_WORK:-$PWD/native/build/pistes}; mkdir -p "$W"; SRC=$PWD/native/src; T=$PWD/native/tools/pistes
cd native/build || exit 1
CC=$(ninja -t commands ski_legacy | grep -- '-c .*src/world/world.cpp' | tail -1)
F=$(echo "$CC" | tr ' ' '\n' | grep '^-[IDstmf]\|^-isystem\|^/' | grep -v '\.cpp$\|\.o$\|g++$\|c++$' | tr '\n' ' ')
g++ $F -O2 -c "$T/ground.cpp" -o "$W/ground.o" || exit 1
L=$(ninja -t commands ski_legacy | tail -1)
O=$(echo "$L" | tr ' ' '\n' | grep '\.o$' | grep -v 'src/main.cpp.o' | tr '\n' ' ')
A=$(echo "$L" | tr ' ' '\n' | grep '\.a$\|^-l\|^-pthread\|\.so' | tr '\n' ' ')
g++ -O2 "$W/ground.o" $O -o "$W/ground" $A && ls -la "$W/ground"
