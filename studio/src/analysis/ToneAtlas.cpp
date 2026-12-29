#include "studio/analysis/ToneAtlas.h"

namespace resoniq {

namespace {

constexpr std::size_t kSize = CaptureFeatures::kCount;
using Matrix = std::array<std::array<double, kSize>, kSize>;

// Eigenvectors of a symmetric matrix by Jacobi rotations: exact enough, and
// always the same steps for the same input. Columns of `vectors` match the
// diagonal left in `m`.
void diagonalise(Matrix& m, Matrix& vectors) {
  vectors = {};
  for (std::size_t i = 0; i < kSize; ++i) vectors[i][i] = 1.0;
  for (int sweep = 0; sweep < 50; ++sweep) {
    double off = 0.0;
    for (std::size_t p = 0; p < kSize; ++p)
      for (std::size_t q = p + 1; q < kSize; ++q) off += m[p][q] * m[p][q];
    if (off < 1e-20) return;
    for (std::size_t p = 0; p < kSize; ++p)
      for (std::size_t q = p + 1; q < kSize; ++q) {
        if (std::abs(m[p][q]) < 1e-15) continue;
        const double theta = (m[q][q] - m[p][p]) / (2.0 * m[p][q]);
        const double t = (theta >= 0.0 ? 1.0 : -1.0) / (std::abs(theta) + std::sqrt(theta * theta + 1.0));
        const double c = 1.0 / std::sqrt(t * t + 1.0), s = t * c;
        const auto turn = [c, s](double& a, double& b) {
          const double before = a;
          a = c * before - s * b;
          b = s * before + c * b;
        };
        for (std::size_t k = 0; k < kSize; ++k) turn(m[k][p], m[k][q]);
        for (std::size_t k = 0; k < kSize; ++k) turn(m[p][k], m[q][k]);
        for (std::size_t k = 0; k < kSize; ++k) turn(vectors[k][p], vectors[k][q]);
      }
  }
}

juce::String shown(std::size_t feature, double value) {
  const auto& info = CaptureFeatures::info()[feature];
  // Frequencies are compared in octaves but read in hertz.
  if (juce::String(info.unit) == "oct") {
    const double hz = 1000.0 * std::exp2(value);
    return hz < 1000.0 ? juce::String(juce::roundToInt(hz)) + " Hz" : juce::String(hz / 1000.0, 1) + " kHz";
  }
  return juce::String(value, 1) + " " + info.unit;
}

const char* title(std::size_t feature) {
  static const std::array<const char*, kSize> names{
      "tonal centre", "tilt", "lows", "mids", "presence", "low end reaching to", "top end reaching to", "break-up point",
      "compression", "2nd harmonic", "3rd harmonic", "4th harmonic", "noise", "attack softening"};
  return names[feature];
}

}  // namespace

ToneAtlas::Vector ToneAtlas::scaled(const CaptureFeatures& features) {
  // Fixed scales, not the spread of the library: the distance between two
  // items then stays the same whatever else is added.
  Vector out;
  const auto values = features.vector();
  for (std::size_t i = 0; i < kSize; ++i) out[i] = static_cast<double>(values[i]) / CaptureFeatures::info()[i].scale;
  return out;
}

ToneAtlas::Vector ToneAtlas::average() const {
  Vector sum{};
  int count = 0;
  for (const auto& [id, item] : items) {
    if (!item.features.valid) continue;
    const auto v = scaled(item.features);
    for (std::size_t i = 0; i < kSize; ++i) sum[i] += v[i];
    ++count;
  }
  for (auto& s : sum) s /= std::max(1, count);
  return sum;
}

void ToneAtlas::add(const juce::String& id, const juce::String& name, const CaptureFeatures& features) {
  if (!features.valid || id.isEmpty()) return;
  auto& item = items[id];
  item.name = name;
  item.features = features;
}

const CaptureFeatures* ToneAtlas::find(const juce::String& id) const {
  const auto found = items.find(id);
  return found != items.end() && found->second.features.valid ? &found->second.features : nullptr;
}

bool ToneAtlas::contains(const juce::String& id) const { return find(id) != nullptr; }

ToneAtlas::Map ToneAtlas::map() const {
  Map out;
  const auto middle = average();
  Matrix spread{};
  std::vector<std::pair<const std::pair<const juce::String, Item>*, Vector>> rows;
  for (const auto& entry : items) {
    if (!entry.second.features.valid) continue;
    auto v = scaled(entry.second.features);
    for (std::size_t i = 0; i < kSize; ++i) v[i] -= middle[i];
    for (std::size_t i = 0; i < kSize; ++i)
      for (std::size_t j = 0; j < kSize; ++j) spread[i][j] += v[i] * v[j];
    rows.push_back({&entry, v});
  }
  if (rows.empty()) return out;

  Matrix vectors;
  diagonalise(spread, vectors);
  std::array<std::size_t, kSize> order;
  double total = 0.0;
  for (std::size_t i = 0; i < kSize; ++i) {
    order[i] = i;
    total += spread[i][i];
  }
  std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return spread[a][a] > spread[b][b]; });

  std::array<Vector, 2> direction{};
  std::array<Axis*, 2> axes{&out.x, &out.y};
  for (std::size_t a = 0; a < 2; ++a) {
    const double share = total > 1e-9 ? spread[order[a]][order[a]] / total : 0.0;
    if (share < 1e-6) continue;  // nothing varies this way: everyone sits on the line
    double sense = 0.0;
    for (std::size_t i = 0; i < kSize; ++i) {
      direction[a][i] = vectors[i][order[a]];
      sense += direction[a][i] * CaptureFeatures::info()[i].direction;
    }
    // The maths leaves the sign open, so meaning settles it: brighter and
    // more driven lie to the right and the top.
    if (sense < 0.0)
      for (auto& d : direction[a]) d = -d;

    std::array<std::size_t, kSize> strongest;
    for (std::size_t i = 0; i < kSize; ++i) strongest[i] = i;
    std::stable_sort(strongest.begin(), strongest.end(),
                     [&](std::size_t x, std::size_t y) { return std::abs(direction[a][x]) > std::abs(direction[a][y]); });
    axes[a]->share = static_cast<float>(share);
    const double top = std::abs(direction[a][strongest[0]]);
    for (std::size_t n = 0; n < 2; ++n) {
      const auto i = strongest[n];
      if (std::abs(direction[a][i]) < 0.6 * top) break;
      const auto& info = CaptureFeatures::info()[i];
      const bool up = direction[a][i] > 0.0;
      const juce::String comma = n > 0 ? ", " : "";
      axes[a]->low += comma + (up ? info.low : info.high);
      axes[a]->high += comma + (up ? info.high : info.low);
    }
  }
  for (const auto& [entry, v] : rows) {
    Place place{entry->first, entry->second.name, 0.0f, 0.0f};
    for (std::size_t i = 0; i < kSize; ++i) {
      place.x += static_cast<float>(v[i] * direction[0][i]);
      place.y += static_cast<float>(v[i] * direction[1][i]);
    }
    out.places.push_back(place);
  }
  return out;
}

std::vector<ToneAtlas::Neighbour> ToneAtlas::nearest(const juce::String& id, int count) const {
  std::vector<Neighbour> out;
  const auto* self = find(id);
  if (self == nullptr) return out;
  const auto mine = scaled(*self), middle = average();
  const auto raw = self->vector();
  for (const auto& [otherId, item] : items) {
    if (otherId == id || !item.features.valid) continue;
    const auto theirs = scaled(item.features);
    const auto other = item.features.vector();
    double sum = 0.0, common = 0.0, apart = 0.0;
    std::size_t shared = 0, different = 0;
    for (std::size_t i = 0; i < kSize; ++i) {
      const double d = theirs[i] - mine[i];
      sum += d * d;
      // What sets both apart from the library, on the same side of it
      const double a = mine[i] - middle[i], b = theirs[i] - middle[i];
      const double together = a * b > 0.0 ? std::min(std::abs(a), std::abs(b)) - std::abs(d) : 0.0;
      if (together > common) {
        common = together;
        shared = i;
      }
      if (std::abs(d) > apart) {
        apart = std::abs(d);
        different = i;
      }
    }
    Neighbour n{otherId, item.name, {}, static_cast<float>(std::sqrt(sum))};
    if (common > 0.0)
      n.reason = juce::String("Shares its ") + title(shared) + " (" + shown(shared, other[shared]) + " and " + shown(shared, raw[shared]) + ")";
    if (apart > 0.25)
      n.reason += juce::String(n.reason.isEmpty() ? "D" : "; d") + "iffers most in " + title(different) + " (" +
                  shown(different, other[different]) + " against " + shown(different, raw[different]) + ")";
    if (n.reason.isEmpty()) n.reason = "No measured difference you would hear";
    out.push_back(n);
  }
  std::stable_sort(out.begin(), out.end(), [](const Neighbour& a, const Neighbour& b) { return a.distance < b.distance; });
  if (static_cast<int>(out.size()) > count) out.resize(static_cast<std::size_t>(std::max(0, count)));
  return out;
}

juce::Result ToneAtlas::save(const juce::File& file) const {
  auto data = editable(root);
  juce::Array<juce::var> list;
  for (const auto& [id, item] : items) {
    auto entry = editable(item.saved);
    auto* o = entry.getDynamicObject();
    o->setProperty("id", id);
    o->setProperty("name", item.name);
    if (item.features.valid) {
      const auto& f = item.features;
      auto features = editable(entry["features"]);
      auto* p = features.getDynamicObject();
      juce::Array<juce::var> response, harmonics;
      for (const float db : f.responseDb) response.add(db);
      for (const float db : f.harmonicDb) harmonics.add(db);
      p->setProperty("responseDb", response);
      p->setProperty("centroidHz", f.centroidHz);
      p->setProperty("tiltDbPerOctave", f.tiltDbPerOctave);
      p->setProperty("lowDb", f.lowDb);
      p->setProperty("midDb", f.midDb);
      p->setProperty("presenceDb", f.presenceDb);
      p->setProperty("lowEdgeHz", f.lowEdgeHz);
      p->setProperty("highEdgeHz", f.highEdgeHz);
      p->setProperty("onsetDb", f.onsetDb);
      p->setProperty("compressionDb", f.compressionDb);
      p->setProperty("harmonicDb", harmonics);
      p->setProperty("noiseDb", f.noiseDb);
      p->setProperty("attackDb", f.attackDb);
      o->setProperty("features", features);
      o->setProperty("measurement", CaptureFeatures::kVersion);
    }
    list.add(entry);
  }
  data.getDynamicObject()->setProperty("version", 1);
  data.getDynamicObject()->setProperty("items", list);
  return writeJson(file, data);
}

juce::Result ToneAtlas::load(const juce::File& file) {
  juce::var data;
  if (const auto result = readJson(file, data); result.failed()) return result;
  const auto* list = data["items"].getArray();
  if (list == nullptr) return juce::Result::fail(file.getFileName() + " holds no items");
  std::map<juce::String, Item> read;
  for (const auto& entry : *list) {
    const auto id = entry["id"].toString();
    if (id.isEmpty()) continue;
    Item item{entry["name"].toString(), {}, entry};
    const auto& p = entry["features"];
    const auto *response = p["responseDb"].getArray(), *harmonics = p["harmonicDb"].getArray();
    // Anything incomplete, or measured by other rules, is kept but counts as
    // not measured yet.
    auto& f = item.features;
    bool whole = static_cast<int>(entry["measurement"]) == CaptureFeatures::kVersion && response != nullptr &&
                 harmonics != nullptr && response->size() == kNumThirds && harmonics->size() == 4;
    const auto number = [&](const juce::var& v) {
      const auto x = static_cast<float>(static_cast<double>(v));
      whole = whole && (v.isDouble() || v.isInt() || v.isInt64()) && std::isfinite(x);
      return x;
    };
    f.centroidHz = number(p["centroidHz"]);
    f.tiltDbPerOctave = number(p["tiltDbPerOctave"]);
    f.lowDb = number(p["lowDb"]);
    f.midDb = number(p["midDb"]);
    f.presenceDb = number(p["presenceDb"]);
    f.lowEdgeHz = number(p["lowEdgeHz"]);
    f.highEdgeHz = number(p["highEdgeHz"]);
    f.onsetDb = number(p["onsetDb"]);
    f.compressionDb = number(p["compressionDb"]);
    f.noiseDb = number(p["noiseDb"]);
    f.attackDb = number(p["attackDb"]);
    if (whole) {
      for (int b = 0; b < kNumThirds; ++b) f.responseDb[static_cast<std::size_t>(b)] = number((*response)[b]);
      for (int h = 0; h < 4; ++h) f.harmonicDb[static_cast<std::size_t>(h)] = number((*harmonics)[h]);
    }
    f.valid = whole;
    if (!whole) f.problem = "Needs measuring again";
    read[id] = item;
  }
  items = std::move(read);
  root = data;
  return juce::Result::ok();
}

}  // namespace resoniq
