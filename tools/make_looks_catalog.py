# Makes cod4coop/looks/catalog.txt, the looks add-on's list of the heads, bodies and first-person hands of the game (the mod's
# CoopLooks.cpp builds
# each one's own zone from the player's own game files: the catalog has names only), from a scan of the game's level zones
# (local/cod4/looks/scan_zones.py: each zone's model names). Usage:
#   python -I tools/make_looks_catalog.py <zones.json> <out catalog.txt> [<depth.json>]
#
# A line of catalog.txt: kind (head / body / hands), the model, the zone it is built from, the English name, the Russian name,
# separated by tabs. The zone: the mod reads a source zone's file only up to the last model it wants from it (CoopLooks.cpp
# CutRest, as MW2 Enhanced's first build), so a model costs how deep it lies in its zone's file. With <depth.json> (the bytes
# into the file at which each model has registered: the game's log lines "looks: depth: <zone> <model> ... <bytes>" of a run
# with coop_looks_qa_depth 1, qa/looks_depth_one.txt, as {zone: {model: [bytes, ...]}}) each model gets the zone that makes
# the whole build read least, a zone's own cost counted as 11 MB (zones_for). Without it: the first zone, in the order of the
# smallest set of zones found that has them all (greedy), that has the model. The names: the model's faction and its
# man (the names the developers gave the models: Zach, Boris ...; the story's men by their names in the game), and what the
# head wears. Left out: the dead men's copies (_dead), the animation and effect models, the dog, the civilians' low-detail
# models. The hands: the five the missions' loadouts give (maps\_loadout.gsc's setViewmodel), named by who wears them; the
# viewhands_player_* models are the scenes' arms, not a loadout's.
import json
import sys

FACTIONS = [
	# (model name part, English, Russian): the first that the model's name has
	("usmc_force", "Force Recon", "Разведка морской пехоты"),
	("usmc_ghillie", "SAS (ghillie suit)", "SAS (маскхалат)"),
	("usmc", "Marines", "Морская пехота"),
	("sas_ct", "SAS", "SAS"),
	("sas_nvg", "SAS (night vision)", "SAS (ПНВ)"),
	("sas_woodland", "SAS (woodland)", "SAS (лес)"),
	("opforce", "Ultranationalists", "Ультранационалисты"),
	("spetsnaz", "Spetsnaz", "Спецназ"),
	("loyalist", "Loyalists", "Лоялисты"),
	("arab_regular", "Al-Asad's army", "Армия Аль-Асада"),
	("cobra_pilot", "Cobra pilots", "Пилоты «Кобры»"),
]

# the story's men (whole bodies, a head in them): model -> English, Russian (the Russian game's own spellings where it shows
# them: "Гас" over Gaz's head in Killhouse; the others unchecked)
PEOPLE = {
	"body_complete_sp_sas_ct_price": ("Price", "Прайс"),
	"body_complete_sp_sas_ct_price_maskup": ("Price (mask)", "Прайс (маска)"),
	"body_complete_sp_sas_nvg_price": ("Price (night vision)", "Прайс (ПНВ)"),
	"body_complete_sp_sas_woodland_price": ("Price (woodland)", "Прайс (лес)"),
	"body_complete_sp_usmc_ghillie_price": ("Lt. Price (ghillie suit)", "Лейтенант Прайс (маскхалат)"),
	"body_complete_sp_sas_woodland_gaz": ("Gaz", "Гас"),
	"body_complete_sp_usmc_mark": ("Griggs", "Григгс"),
	"body_complete_sp_usmc_mark_nod": ("Griggs (night vision)", "Григгс (ПНВ)"),
	"body_complete_sp_usmc_force_mark": ("Griggs (Russia)", "Григгс (Россия)"),
	"body_complete_sp_usmc_vasquez": ("Vasquez", "Васкес"),
	"body_complete_sp_zakhaev": ("Zakhaev", "Захаев"),
	"body_complete_onearm_sp_zakhaev": ("Zakhaev (one arm)", "Захаев (без руки)"),
	"body_complete_gimp_sp_zakhaev": ("Zakhaev (artificial arm)", "Захаев (протез)"),
	"body_complete_sp_zakhaevs_son": ("Victor Zakhaev", "Виктор Захаев"),
	"body_complete_sp_zakhaevs_son_coup": ("Victor Zakhaev (The Coup)", "Виктор Захаев (Переворот)"),
	"body_complete_sp_arab_regular_al_asad": ("Al-Asad", "Аль-Асад"),
	"body_complete_sp_arab_regular_al_asad_dmg": ("Al-Asad (beaten)", "Аль-Асад (избитый)"),
	"body_complete_sp_vip": ("Nikolai", "Николай"),
	"body_complete_sp_vip_pres": ("The VIP on the plane", "VIP в самолёте"),
	"body_complete_sp_russian_farmer": ("Farmer", "Фермер"),
	"body_complete_sp_cobra_pilot_desert_velinda": ("Pelayo (desert)", "Пелайо (пустыня)"),
	"body_complete_sp_cobra_pilot_woodland_velinda": ("Pelayo (woodland)", "Пелайо (лес)"),
	"body_complete_sp_cobra_pilot_desert_zack": ("Pilot (desert)", "Пилот (пустыня)"),
	"body_complete_sp_cobra_pilot_woodland_zack": ("Pilot (woodland)", "Пилот (лес)"),
	"body_complete_sp_sas_ct_ac130": ("Soldier (AC-130)", "Боец (AC-130)"),
	"body_complete_sp_spetsnaz_boris_sp_ac130": ("Boris (AC-130)", "Борис (AC-130)"),
}

# the developers' names of the models (a soldier's name in a model's name), in Russian letters
NAMES = {
	"james": "Джеймс", "ryan": "Райан", "zach": "Зак", "sami": "Сами", "benjamin": "Бенджамин", "charles": "Чарльз",
	"mitchel": "Митчел", "neal": "Нил", "william": "Уильям", "hugh": "Хью", "mac": "Мак", "peter": "Питер", "todd": "Тодд",
	"zied": "Зиед", "boris": "Борис", "demetry": "Деметрий", "vlad": "Влад", "yuri": "Юрий", "collins": "Коллинз",
	"derik": "Дерик", "geoff": "Джефф", "david": "Дэвид", "justin": "Джастин", "alex": "Алекс", "josh": "Джош",
	"mackey": "Макки", "tom": "Том", "chad": "Чад", "asad": "Асад", "sadiq": "Садик", "suren": "Сурен", "tariq": "Тарик",
	"yasir": "Ясир",
}

# what a head wears, or a body's kind
WEARS = [
	("3hole_ski_mask", "balaclava, three holes", "балаклава с тремя прорезями"),
	("ski_mask", "balaclava", "балаклава"),
	("fullwrap", "face wrap", "платок на лице"),
	("mowrap", "face wrap", "платок на лице"),
	("gas_mask", "gas mask", "противогаз"),
	("headset", "headset", "гарнитура"),
	("beanie", "beanie", "шапка"),
	("helmet", "helmet", "каска"),
	("hat", "hat", "кепка"),
	("nomex", "hood", "подшлемник"),
	("goggles", "goggles", "очки"),
	("nod", "night vision", "ПНВ"),
	("at4", "AT4 gunner", "гранатомётчик"),
	("assault", "assault", "штурмовик"),
	("support", "support", "пулемётчик"),
	("coup", "The Coup", "Переворот"),
]

# the first-person hands: model -> English, Russian (the factions' names above)
HANDS = {
	"viewhands_black_kit": ("SAS", "SAS"),
	"viewhands_sas_woodland": ("SAS (woodland)", "SAS (лес)"),
	"viewhands_marine_sniper": ("SAS (ghillie suit)", "SAS (маскхалат)"),
	"viewmodel_base_viewhands": ("Marines", "Морская пехота"),
	"viewhands_op_force": ("Ultranationalists", "Ультранационалисты"),
}

LEFT_OUT = ("_dead", "body_animate", "body_splash", "head_tip", "viewhands", "lowres", "dog")


def faction(model):
	for part, en, ru in FACTIONS:
		if part in model:
			return en, ru
	return None


def man(model):
	# the developers' name of the man (the first known one after the faction: head_sp_usmc_zach_zach_body -> zach)
	for word in model.split("_"):
		if word in NAMES:
			return word.capitalize(), NAMES[word]
	return None


def wears(model):
	en, ru = [], []
	rest = model
	for part, e, r in WEARS:
		if part in rest:
			en.append(e)
			ru.append(r)
			rest = rest.replace(part, "")
	return en, ru


def letter(model):
	# a body without a man's name: its letter (body_sp_opforce_c -> C)
	last = model.split("_")[-1]
	return last.upper() if len(last) == 1 else ""


def name(model):
	if model in PEOPLE:
		return PEOPLE[model]
	f = faction(model)
	if not f:
		return None
	m = man(model)
	w_en, w_ru = wears(model)
	en, ru = f[0], f[1]
	if m:
		en += ": " + m[0]
		ru += ": " + m[1]
	elif letter(model):
		en += " " + letter(model)
		ru += " " + letter(model)
	if w_en:
		en += " (" + ", ".join(w_en) + ")"
		ru += " (" + ", ".join(w_ru) + ")"
	return en, ru


ZONE_COST = 11 * 1048576  # what loading and unloading one more source zone costs, as bytes read (QA 2026-12-22: about 100 ms, 9 ms a MB)


# the zone of each model with which the build reads least: a zone is read up to the deepest model taken from it. Starts with
# every model in the zone where it lies least deep, then moves models, or all of a zone's, while the sum gets smaller
def zones_for(models, depth):
	def cost(assign):
		deep = {}
		for m, z in assign.items():
			deep[z] = max(deep.get(z, 0), depth[z][m][0])
		return sum(deep.values()) + ZONE_COST * len(deep), deep

	has = {m: sorted(z for z in depth if m in depth[z]) for m in models}
	for m in models:
		if not has[m]:
			raise SystemExit("the depth file has no zone with " + m)
	assign = {m: min(has[m], key=lambda z: (depth[z][m][0], z)) for m in models}
	best, deep = cost(assign)
	better = True
	while better:
		better = False
		for zone in sorted(set(assign.values())):
			trial = dict(assign)
			for m in models:
				if assign[m] != zone:
					continue
				others = [z for z in has[m] if z != zone]
				if not others:
					trial = None
					break
				trial[m] = min(others, key=lambda z: (max(0, depth[z][m][0] - deep.get(z, 0)) + (0 if z in deep else ZONE_COST), z))
			if trial:
				c, d = cost(trial)
				if c < best:
					assign, best, deep, better = trial, c, d, True
		for m in models:
			for z in has[m]:
				if z != assign[m]:
					trial = dict(assign)
					trial[m] = z
					c, d = cost(trial)
					if c < best:
						assign, best, deep, better = trial, c, d, True
	return assign, deep


def main():
	zones = json.load(open(sys.argv[1], encoding="utf-8"))
	depth = json.load(open(sys.argv[3], encoding="utf-8")) if len(sys.argv) > 3 else None
	where = {}
	for zone, info in zones.items():
		for model in info["models"]:
			where.setdefault(model, []).append(zone)
	models = sorted(m for m in where if (m.startswith("head_") or m.startswith("body_")) and not any(x in m for x in LEFT_OUT))
	# the smallest set of zones that has them all (greedy: the zone with most of the models left, the name for ties)
	left, order = set(models), []
	while left:
		best = max(sorted(zones), key=lambda z: len(left & set(zones[z]["models"])))
		order.append(best)
		left -= set(zones[best]["models"])
	for model in HANDS:
		if model not in where:
			raise SystemExit("no zone has " + model)
	chosen, read = None, {}
	if depth:
		chosen, read = zones_for(models + sorted(HANDS), depth)
		order = sorted(read, key=lambda z: (-read[z], z))
	lines = []
	for model in models:
		n = name(model)
		if not n:
			raise SystemExit("no name for " + model)
		zone = chosen[model] if chosen else next(z for z in order if z in where[model])
		kind = "head" if model.startswith("head_") else "body"
		lines.append("\t".join((kind, model, zone, n[0], n[1])))
	# the hands: (without the depths) from a zone the bodies and heads are built from already, where one has them
	for model, n in HANDS.items():
		zone = chosen[model] if chosen else next((z for z in order if z in where[model]), None)
		if not zone:
			zone = sorted(where[model])[0]
			order.append(zone)
		lines.append("\t".join(("hands", model, zone, n[0], n[1])))
	# bodies first, then heads, then hands; each by its English name
	rank = {"body": 0, "head": 1, "hands": 2}
	lines.sort(key=lambda l: (rank[l.split("\t")[0]], l.split("\t")[3].lower()))
	with open(sys.argv[2], "w", encoding="utf-8", newline="\n") as out:
		out.write("# The looks add-on: the heads, bodies and first-person hands of the game. Made by tools/make_looks_catalog.py (names\n")
		out.write("# only: each model's own zone is built on the player's PC from his own game files).\n")
		out.write("# kind<TAB>model<TAB>zone it is built from<TAB>English name<TAB>Russian name\n")
		for l in lines:
			out.write(l + "\n")
	print(len(lines), "models,", len(order), "source zones:", " ".join(order))
	if read:
		print("read to build them all: %.1f MB (%s)" % (sum(read.values()) / 1048576.0, ", ".join("%s %.1f" % (z, read[z] / 1048576.0) for z in order)))


if __name__ == "__main__":
	main()
