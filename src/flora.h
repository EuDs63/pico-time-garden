#pragma once
#include "mesh.h"
struct Piece {
    V mid;
    size_t first, count;
    float dist;
};
struct Flower {
    Mesh body,leaves,sparks;
    std::vector<Piece> pieces;
    V sortedAt{};
    void build(const Plant& plant,float stage,bool compact=false);
    bool order(Mesh& out,V eye,bool force);
};
