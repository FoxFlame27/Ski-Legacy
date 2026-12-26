// Takes the triangles nobody can see out of a finished, uncompressed model, in place: slim model.glb error [ratio]
// (error: of the model's size, e.g. 0.0015 = 4 cm on a 27 m house). The vertices stay as they are; only the index lists get
// shorter. Build: g++ -O2 -std=c++20 -I<cgltf> -I<meshoptimizer>/src slim.cpp <meshoptimizer>/src/*.cpp -o slim
#define CGLTF_IMPLEMENTATION
#include "cgltf.h"
#include "meshoptimizer.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
int main(int c, char** v) {
  if (c < 3) return 1;
  const float err = float(std::atof(v[2])), ratio = c > 3 ? float(std::atof(v[3])) : 0.3f;
  cgltf_options o{}; cgltf_data* d = nullptr;
  if (cgltf_parse_file(&o, v[1], &d) || cgltf_load_buffers(&o, d, v[1])) return 2;
  FILE* f = std::fopen(v[1], "rb"); std::fseek(f, 0, SEEK_END); std::vector<char> file(size_t(std::ftell(f))); std::rewind(f);
  if (std::fread(file.data(), 1, file.size(), f) != file.size()) return 3;
  std::fclose(f);
  uint32_t jl; std::memcpy(&jl, &file[12], 4);
  std::string json(&file[20], jl);
  char* bin = &file[20 + jl + 8];
  std::vector<std::pair<std::string, size_t>> done;
  for (size_t m = 0; m < d->meshes_count; m++) for (size_t q = 0; q < d->meshes[m].primitives_count; q++) {
    auto& pr = d->meshes[m].primitives[q];
    const cgltf_accessor *P = nullptr, *N = nullptr, *U = nullptr;
    for (size_t k = 0; k < pr.attributes_count; k++) { auto& A = pr.attributes[k]; if (A.type == cgltf_attribute_type_position) P = A.data; if (A.type == cgltf_attribute_type_normal) N = A.data; if (A.type == cgltf_attribute_type_texcoord && !A.index) U = A.data; }
    if (!P || !N || !U || !pr.indices || pr.indices->count < 12000 || pr.indices->component_type != cgltf_component_type_r_32u) continue;
    const size_t n = P->count, ni = pr.indices->count;
    std::vector<float> pos(n * 3), at(n * 5);
    for (size_t i = 0; i < n; i++) { cgltf_accessor_read_float(P, i, &pos[i * 3], 3); cgltf_accessor_read_float(N, i, &at[i * 5], 3); cgltf_accessor_read_float(U, i, &at[i * 5 + 3], 2); }
    std::vector<uint32_t> I(ni), L(ni);
    for (size_t i = 0; i < ni; i++) I[i] = uint32_t(cgltf_accessor_read_index(pr.indices, i));
    const float w[5] = {0.1f, 0.1f, 0.1f, 10, 10};
    const size_t k = meshopt_simplifyWithAttributes(L.data(), I.data(), ni, pos.data(), n, 12, at.data(), 20, w, 5, nullptr, size_t(double(ni / 3) * ratio) * 3, err, meshopt_SimplifyPrune, nullptr);
    std::printf("%s: %zu -> %zu triangles\n", v[1], ni / 3, k / 3);
    if (!k || k >= ni) continue;
    std::memcpy(bin + pr.indices->buffer_view->offset + pr.indices->offset, L.data(), k * 4);
    // (the accessor's count in the text, the text's length kept with blanks)
    const std::string a = "\"count\":" + std::to_string(ni), b = "\"count\":" + std::to_string(k);
    const size_t at0 = json.find(a + ","), at1 = at0 == std::string::npos ? json.find(a + "}") : at0;
    if (at1 == std::string::npos || json.find(a + ",", at1 + 1) != std::string::npos) { std::printf("  its count is not found once: left alone\n"); return 4; }
    json.replace(at1, a.size(), b); json.append(a.size() - b.size(), ' ');
  }
  std::memcpy(&file[20], json.data(), jl);
  f = std::fopen(v[1], "wb"); std::fwrite(file.data(), 1, file.size(), f); std::fclose(f);
  return 0;
}
