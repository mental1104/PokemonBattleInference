#include "../src/turn_contract.hpp"
#include "domain_json.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <utility>

namespace {
using pbi::contract::Json;
/// 单条记录粒度计量，不构造完整JSON树；所有领域图/概率/事件仍由真实Core产生。
struct Measurement {
  std::uint64_t nodes = 0, edges = 0, paths = 0, events = 0;
  std::uint64_t graph_bytes = 0, charged_bytes = 0, maximum_node_bytes = 0, maximum_edge_bytes = 0, maximum_path_bytes = 0;
  std::optional<Json> first_byte_limit;
};
/// @param graph 真实完整图；@return 原五字段图对象的空节点/边骨架，保留真实SCC/统计/截断。
Json Skeleton(const pbi::BattleGraph& graph) {
  const auto& stats = graph.Statistics();
  const auto& counts = stats.terminal_counts;
  auto truncations = Json::array();
  for (const auto reason : graph.Truncations()) truncations.push_back(pbi::test_vectors::Truncation(reason));
  return {{"nodes", Json::array()}, {"edges", Json::array()}, {"components", pbi::test_vectors::Components(graph.Components())},
      {"truncations", std::move(truncations)}, {"statistics", {{"nodes", stats.nodes}, {"edges", stats.edges}, {"max_turn_number", stats.max_turn_number},
          {"closed_cycles", stats.closed_cycles}, {"terminal_reachable_cycles", stats.terminal_reachable_cycles},
          {"terminal_counts", {{"attacker_wins", counts.attacker_wins}, {"defender_wins", counts.defender_wins}, {"draws", counts.draws},
              {"non_terminal", counts.non_terminal}, {"unknown", counts.unknown}}}}}};
}
/// @param measurement 显式累计的本地计量；@param bytes 当前正式Projection::Charge对应字节。
/// @param location 原node/edge/path定位；只记录首次32MiB越界，继续完整计量而不裁数据。
void Charge(Measurement& measurement, std::uint64_t bytes, Json location) {
  if (!measurement.first_byte_limit && measurement.charged_bytes + bytes > PBI_V1_MAX_RESULT_BYTES) {
    location["charged_before"] = measurement.charged_bytes;
    location["record_bytes"] = bytes;
    location["event_paths_before"] = measurement.paths;
    location["events_before"] = measurement.events;
    measurement.first_byte_limit = std::move(location);
  }
  measurement.charged_bytes += bytes;
}
/// @param graph 真实完整图；@return 与正式FullGraphJson相同字节/计费、完整path/event计数及最大记录。
/// JSON只保留单节点或单事件，容器标点按真实空数组骨架精确计入，不生成巨型Json树。
Measurement Measure(const pbi::BattleGraph& graph) {
  Measurement result;
  result.nodes = graph.Nodes().size(); result.edges = graph.Edges().size();
  auto skeleton = Skeleton(graph);
  result.graph_bytes = skeleton.dump().size();
  if (result.nodes) result.graph_bytes += result.nodes - 1;
  if (result.edges) result.graph_bytes += result.edges - 1;
  for (const auto& node : graph.Nodes()) {
    auto path = Json::array();
    for (const auto id : graph.RepresentativePath(node.id)) path.push_back(id.value);
    const Json record{{"id", node.id.value}, {"state", pbi::contract::StateJson(node.state)}, {"outcome", pbi::test_vectors::Outcome(node.outcome)},
        {"reason", pbi::test_vectors::Reason(node.reason)}, {"predecessor_node", node.predecessor_node ? Json(node.predecessor_node->value) : Json(nullptr)},
        {"predecessor_edge", node.predecessor_edge ? Json(node.predecessor_edge->value) : Json(nullptr)}, {"path", std::move(path)}};
    const auto bytes = record.dump().size();
    result.graph_bytes += bytes; result.maximum_node_bytes = std::max<std::uint64_t>(result.maximum_node_bytes, bytes);
    Charge(result, bytes, {{"kind", "node"}, {"node_id", node.id.value}});
  }
  for (const auto& edge : graph.Edges()) {
    Json record{{"id", edge.id.value}, {"source", edge.source.value}, {"target", edge.target.value}, {"probability", pbi::test_vectors::Fraction(edge.probability)},
        {"source_key", edge.source_key ? Json(*edge.source_key) : Json(nullptr)}};
    Charge(result, record.dump().size(), {{"kind", "edge"}, {"edge_id", edge.id.value}});
    record["paths"] = Json::array();
    std::uint64_t edge_bytes = record.dump().size();
    // 保存事件路径视图，保证遍历期间借用对象有效。
    const auto paths = edge.events.Paths();
    if (!paths.empty()) edge_bytes += paths.size() - 1;
    std::size_t path_index = 0;
    for (const auto& path : paths) {
      const Json base{{"events", Json::array()}, {"probability", pbi::test_vectors::Fraction(path.probability)}};
      std::uint64_t bytes = base.dump().size();
      if (!path.events.empty()) bytes += path.events.size() - 1;
      for (const auto& event : path.events) bytes += pbi::test_vectors::Event(event).dump().size();
      Charge(result, bytes, {{"kind", "path"}, {"edge_id", edge.id.value}, {"path_index", path_index}});
      ++result.paths; result.events += path.events.size(); ++path_index;
      edge_bytes += bytes; result.maximum_path_bytes = std::max(result.maximum_path_bytes, bytes);
    }
    result.graph_bytes += edge_bytes; result.maximum_edge_bytes = std::max(result.maximum_edge_bytes, edge_bytes);
  }
  Charge(result, skeleton.at("components").dump().size(), {{"kind", "components"}});
  return result;
}
/// @param value 完整计量；@return 仅输出小体积事实报告，不输出整个图或状态输入。
Json Report(const Measurement& value) {
  return {{"nodes", value.nodes}, {"edges", value.edges}, {"event_paths", value.paths}, {"events", value.events},
      {"full_graph_json_bytes", value.graph_bytes}, {"projection_charged_bytes", value.charged_bytes},
      {"maximum_node_bytes", value.maximum_node_bytes}, {"maximum_edge_bytes", value.maximum_edge_bytes}, {"maximum_path_bytes", value.maximum_path_bytes},
      {"first_byte_limit", value.first_byte_limit ? *value.first_byte_limit : Json(nullptr)}};
}
} // namespace

/// 无参数；stdin是同原PG状态的正式单操作ABI请求，stdout只输出计量和完整校验事实。
/// @return 成功为0；不改库/源预算，不落大产物、不访问数据库或网络，失败明确非零。
int main() {
  try {
    Json envelope;
    std::cin >> envelope;
    const auto& operations = envelope.at("operations");
    if (!operations.is_array() || operations.size() != 1 ||
        operations.at(0).at("kind") != "fixed_battle") {
      throw std::invalid_argument("expected one fixed_battle operation");
    }
    const auto request = pbi::contract::ReadFixedBattleRequest(operations.at(0), 65536, 2000000, 8000000);
    auto control_options = request.options;
    control_options.graph_limits = {512, 512, request.initial.View().turn_number + 1};
    const auto control = pbi::InferFixedBattle(request.initial, request.knowledge, control_options);
    const auto control_measurement = Measure(control.graph);
    const auto actual_control_bytes = pbi::test_vectors::Graph(control.graph).dump().size();
    if (control_measurement.graph_bytes != actual_control_bytes) throw std::runtime_error("record counter framing did not reproduce actual control JSON");
    const auto result = pbi::InferFixedBattle(request.initial, request.knowledge, request.options);
    auto report = Report(Measure(result.graph));
    report["control_full_graph_json_bytes"] = actual_control_bytes;
    report["control_record_counter_matches_actual_json"] = true;
    std::cout << report.dump(2) << '\n';
    return 0;
  } catch (const std::exception& error) {
    std::cout << Json{{"error", error.what()}}.dump() << '\n';
    return 1;
  }
}
