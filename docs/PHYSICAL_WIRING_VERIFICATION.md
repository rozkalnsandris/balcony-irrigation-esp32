# Fiziskās montāžas pārbaude (bez obligātas fotografēšanas)

2026-12-02 īpašnieka lēmums: foto netiks iesniegti; fotografēšana un foto pielikumi nav projekta priekšnosacījums. Šis ir #2 pump-OFF apskates references dokuments, nevis regulārs uzdevums. Faktiskā montāža nav neatkarīgi verificēta. Vēsturiskā suppression instalācija un īsais stabilitātes tests paliek vēsturiski pierādījumi, nevis pašreizējās montāžas apliecinājums.

## Drošība

Pirms pieskaršanās spailēm vai komponentiem atvienot sūkņa/motora barošanu. Neveikt pārspraušanu zem sprieguma, sūkņa ON komandu vai dzīvu testu. Neskaidrā situācijā apstāties; neko neuzminēt.

## Pārbaudāmie fakti, ja nepieciešama fiziska pārbaude

- Releja sūkņa strāvas ceļš: COM → NO, NC netiek izmantots. Identificēt faktisko vadu ceļu un termināļu marķējumu.
- 1N5408 pāri motora termināļiem: pārbaudīt abus pieslēgumus, motora +/− un diodes joslas galu.
- 100 nF un 470 µF kondensatoru faktiskie pieslēgumi un elektrolītiskā kondensatora polaritāte.
- MUX S1 paliek GPIO12; pāreja uz GPIO25 tikai pēc atsevišķi apstiprinātas faktiskās vada pārlikšanas.

Dokumentēt tikai konkrētus lokālas apskates vai atbilstoša mērījuma rezultātus, datumu un pierādījuma veidu. Īpašnieka ziņojums jānošķir no neatkarīgas verifikācijas; nezināmos faktus atzīmēt UNKNOWN. Attēli nav nepieciešami.

## Turpmākā rīcība

Parastajam legacy source darbam un jau verificētajam OTA nav atsevišķa apskates uzdevuma tikai dokumentēšanas dēļ. Ja aparatūra mainīta vai tiek plānota jauna aktuatora drošības režīma aktivizācija, nepieciešamie faktiskie drošības pierādījumi paliek spēkā. #75 pārskatītā prasība (2026-12-09): viens ESP32 un esošais NO relejs, 45 s termiņš ar kontroliera darbībai pakārtotu GPTimer atslēgšanu. Papildu ražošanas taimeris nav paredzēts; kontroliera vai releja atteices gadījumā fiziskais termiņš nav garantēts. Izolētā testa, fiziskās montāžas, NVS/clock un atsevišķas release pārbaudes prasības saglabājas. Sūkņa tests, pārvadošana vai LIVE izmaiņas prasa atsevišķu autorizāciju. Foto neesamība pati par sevi nav bloķētājs.
