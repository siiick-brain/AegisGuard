extends RefCounted

const MAX_FEED := 5
var feed: Array[String] = []
var ranking := ""
var _scores: Dictionary = {}


func kill(killer: int, victim: int) -> void:
	_scores[killer] = score(killer) + 1
	feed.push_front("%d eliminated %d" % [killer, victim])
	if feed.size() > MAX_FEED:
		feed.pop_back()


func score(player: int) -> int:
	return int(_scores.get(player, 0))


func reset() -> void:
	_scores.clear()
	feed.clear()
	ranking = ""


func finish(positions: Array[Dictionary]) -> void:
	var rows: Array[String] = ["Round complete"]
	for index in range(positions.size()):
		var entry := positions[index]
		rows.append("%d. Player %d   %d" % [index + 1, entry.id, entry.score])
	ranking = "\n".join(rows)
