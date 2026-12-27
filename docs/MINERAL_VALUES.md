# Measured values used for metals, ores, minerals and gems

Colours: linear RGB at straight view, worked out from the reflection spectra (400 to 700 nm in steps of 20, polished, in air) on
webmineral.com with the CIE 1931 observer and D65 daylight; where a mineral has two spectra, their mean. Hardness: Mohs, same pages.

| Mineral | R | G | B | Mohs |
|---|---|---|---|---|
| galena | 0.413 | 0.421 | 0.478 | 2.5 |
| pyrite | 0.559 | 0.544 | 0.436 | 6.5 |
| chalcopyrite | 0.420 | 0.363 | 0.214 | 3.5 |
| magnetite | 0.209 | 0.203 | 0.211 | 5.5-6 |
| hematite | 0.263 | 0.287 | 0.316 | 6.5 |
| sphalerite | 0.161 | 0.166 | 0.179 | 3.5-4 |
| stibnite | 0.361 | 0.402 | 0.435 | 2 |
| molybdenite | 0.318 | 0.334 | 0.393 | 1 |
| arsenopyrite | 0.509 | 0.509 | 0.507 | 5 |
| chromite | 0.115 | 0.120 | 0.130 | 5.5 |
| ilmenite | 0.191 | 0.188 | 0.195 | 5-5.5 |
| pyrolusite | 0.238 | 0.251 | 0.249 | 6-6.5 |
| bornite | 0.291 | 0.213 | 0.171 | 3 |
| covellite | 0.101 | 0.141 | 0.219 | 1.5-2 |
| osmium | 0.638 | 0.653 | 0.645 | 6-7 |
| iridium | 0.731 | 0.713 | 0.686 | 6-7 |
| iron | 0.595 | 0.569 | 0.532 | 4-5 |
| bismuth | 0.689 | 0.633 | 0.602 | 2-2.5 |
| marcasite | 0.506 | 0.520 | 0.464 | 6-6.5 |
| pyrrhotite | 0.413 | 0.372 | 0.316 | 3.5-4 |
| cobaltite | 0.552 | 0.503 | 0.484 | 5.5 |
| graphite | 0.151 | 0.140 | 0.133 | 1.5-2 |

Metals below: pure metal, linear RGB. Gold and silver from Adobe's metal reference, copper and platinum from physicallybased.info.
The microscope spectra of natural pieces on webmineral.com give gold and silver darker and greener than photographs show them.
Copper and osmium carry a thin film (orange-red, blue), matched to photographs. The `tarnish` dial sets it; `metal:copper` also has a trace
of it everywhere, so its default is 0.910 0.510 0.350. `metal_color` takes the pure value.

| Metal | R | G | B | Mohs |
|---|---|---|---|---|
| gold | 1.000 | 0.710 | 0.315 | 2.5-3 |
| silver | 0.987 | 0.983 | 0.967 | 2.5-3 |
| copper | 0.932 | 0.623 | 0.522 | 2.5-3 |
| platinum | 0.765 | 0.730 | 0.676 | 4-4.5 |

Gems: light bending and doubling from the table of the International Gem Society, fire (index at 430.8 less 686.7 nm) from gemselect.com.
Not found there, so these are common textbook values: fire of tsavorite 0.028 and almandine garnet 0.024.

Stones that light goes into (`gem:jade` and the rest). The shader uses one index per stone; colours and how far light gets are matched to photographs.

| Stone | Index in tables | Used | Density | Mohs | From |
|---|---|---|---|---|---|
| jade (jadeite) | 1.666-1.680 | 1.66 | 3.34 | 6.5-7 | CAMEO, GIA |
| jade (nephrite) | 1.606-1.632 | 1.66 | 2.95 | 6-6.5 | LibreTexts |
| malachite | 1.655-1.909 | 1.85 | 3.6-4.0 | 3.5-4 | Wikipedia, geology.com |
| rhodochrosite | 1.597-1.817 | 1.75 | 3.4-3.7 | 3.5-4 | CAMEO, IGS |
| tiger's eye | 1.544-1.553 | 1.55 | 2.64-2.71 | 7 (quartz) | gemdat.org |
| ocean jasper (chalcedony) | 1.530-1.543 | 1.54 | 2.55-2.70 | 6.5-7 | gemdat.org, gemstones.com |
| olivine | 1.65-1.69 | 1.672 | 3.34 | 6.5-7 | GIA |

The steel-grey layers in tiger's eye reflect as hematite in the first table.

# Glow under ultraviolet light

Linear RGB of the glow, longwave (365 nm) and shortwave (254 nm), and seconds of afterglow. The hue follows the source named; how strong each is, and every row marked
"estimate", is a judgement of ours. Single stones differ widely, and iron puts the glow out. Sources: the luminescence chapter of the Geology LibreTexts gemology book; GIA, Gems & Gemology, Summer 2014 (star opal).

| Stone | Longwave | Shortwave | Afterglow, s | Hue from |
|---|---|---|---|---|
| diamond | 0.10, 0.24, 0.80 | 0.04, 0.09, 0.28 | 0.3 | LibreTexts |
| ruby | 1.00, 0.02, 0.05 | 0.35, 0.01, 0.02 | 0.0 | LibreTexts |
| star-ruby | 0.80, 0.015, 0.04 | 0.28, 0.01, 0.015 | 0.0 | estimate |
| pink-sapphire | 0.95, 0.07, 0.09 | 0.30, 0.02, 0.03 | 0.0 | estimate |
| yellow-sapphire | 0.45, 0.20, 0.04 | 0.10, 0.05, 0.01 | 0.0 | estimate |
| spinel | 0.90, 0.02, 0.03 | 0.20, 0.01, 0.01 | 0.0 | LibreTexts |
| alexandrite | 0.40, 0.01, 0.02 | 0.35, 0.01, 0.02 | 0.0 | LibreTexts |
| emerald | 0.14, 0.005, 0.01 | 0.04, 0.0, 0.0 | 0.0 | estimate |
| zircon | 0.60, 0.28, 0.03 | 0.75, 0.45, 0.05 | 0.0 | LibreTexts |
| kunzite | 0.95, 0.33, 0.10 | 0.40, 0.13, 0.05 | 0.8 | LibreTexts |
| morganite | 0.12, 0.05, 0.16 | 0.08, 0.03, 0.10 | 0.0 | estimate |
| topaz | 0.15, 0.13, 0.03 | 0.05, 0.05, 0.03 | 0.0 | LibreTexts |
| white-opal | 0.45, 0.60, 0.85 | 0.35, 0.50, 0.65 | 2.0 | GIA, a star opal |
| crystal-opal | 0.30, 0.45, 0.70 | 0.25, 0.36, 0.50 | 2.0 | GIA, a star opal |
| fire-opal | 0.10, 0.09, 0.03 | 0.08, 0.09, 0.03 | 0.3 | estimate |
| moonstone | 0.05, 0.09, 0.22 | 0.16, 0.07, 0.04 | 0.0 | LibreTexts |
| calcite (`uv_color`) | 1.00, 0.16, 0.36 | 0.14, 0.34, 1.00 | 0.6 | estimate |
| red-calcite (`uv_color`) | 0.75, 0.07, 0.05 | 1.00, 0.09, 0.04 | 0.2 | estimate |
| dripstone (`uv_color`) | 1.00, 0.90, 0.68 | 0.62, 0.80, 1.00 | 1.5 | estimate |
| willemite (`uv_color`) | 0.09, 1.00, 0.15 | 0.08, 1.00, 0.13 | 1.0 | estimate |
| fluorite (`uv_color`) | 0.20, 0.13, 1.00 | 0.20, 0.13, 1.00 | 0.3 | LibreTexts |
| scheelite (`uv_color`) | 0.02, 0.03, 0.05 | 0.24, 0.55, 1.00 | 0.0 | estimate |
| ruby (`uv_color`) | 1.00, 0.02, 0.04 | 0.25, 0.01, 0.01 | 0.0 | estimate |
| autunite (`uv_color`) | 0.42, 1.00, 0.05 | 0.42, 1.00, 0.05 | 0.0 | estimate |
| adamite (`uv_color`) | 0.20, 1.00, 0.14 | 0.20, 1.00, 0.14 | 0.0 | estimate |
| sphalerite (`uv_color`) | 1.00, 0.36, 0.03 | 0.30, 0.10, 0.01 | 0.5 | estimate |
