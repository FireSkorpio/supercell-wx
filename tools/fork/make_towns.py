#!/usr/bin/env python3
"""Makes scwx-qt/res/fork/towns.csv from two US Census Bureau files.

Both are public domain:
  2024_Gaz_place_national.txt (inside the zip of the same name)
    https://www2.census.gov/geo/docs/maps-data/data/gazetteer/2024_Gazetteer/
  sub-est2024.csv (population estimates)
    https://www2.census.gov/programs-surveys/popest/datasets/2020-2024/cities/totals/

Usage: make_towns.py GAZETTEER_TXT POPULATION_CSV OUTPUT_CSV

Census designated places have no population estimate, so theirs is 0.
"""
import csv
import re
import sys

SUFFIX = re.compile(
    r" (city and borough|consolidated government|metropolitan government"
    r"|metro government|unified government|urban county|metro township"
    r"|charter township|city|town|village|borough|municipality|corporation"
    r"|CDP|comunidad|zona urbana)( \(balance\))?$")
SPECIAL = {
    "Nashville-Davidson": "Nashville",
    "Louisville/Jefferson County": "Louisville",
    "Lexington-Fayette": "Lexington",
    "Athens-Clarke County": "Athens",
    "Augusta-Richmond County": "Augusta",
    "Macon-Bibb County": "Macon",
    "Butte-Silver Bow (balance)": "Butte",
}
# The city limits include islands far out at sea
MOVED = {("San Francisco", "CA"): (37.7793, -122.4193)}


def read_population(path):
    population = {}
    with open(path, encoding="latin-1", newline="") as source:
        for row in csv.DictReader(source):
            # 162: a whole incorporated place, 170: consolidated city
            if row["SUMLEV"] == "162":
                population[row["STATE"] + row["PLACE"]] = int(
                    row["POPESTIMATE2024"])
    return population


def main():
    gazetteer, population_file, output = sys.argv[1:]
    population = read_population(population_file)
    towns = []
    with open(gazetteer, encoding="utf-8", newline="") as source:
        for row in csv.DictReader(source, delimiter="\t"):
            row = {key.strip(): value.strip() for key, value in row.items()}
            name = SUFFIX.sub("", row["NAME"])
            name = SPECIAL.get(name, name)
            latitude, longitude = MOVED.get(
                (name, row["USPS"]),
                (float(row["INTPTLAT"]), float(row["INTPTLONG"])))
            towns.append((name, row["USPS"], latitude, longitude,
                          population.get(row["GEOID"], 0)))
    towns.sort(key=lambda town: (town[1], town[0], town[2]))
    with open(output, "w", encoding="utf-8", newline="\n") as target:
        for name, state, latitude, longitude, people in towns:
            # The name is last because it can hold a comma
            target.write(
                f"{state},{latitude:.4f},{longitude:.4f},{people},{name}\n")
    print(len(towns), "towns")


if __name__ == "__main__":
    main()
