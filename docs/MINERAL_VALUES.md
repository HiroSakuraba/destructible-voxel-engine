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
