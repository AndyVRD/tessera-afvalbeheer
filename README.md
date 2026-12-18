<img width="1280" height="720" alt="store" src="https://github.com/user-attachments/assets/ecb686e7-523b-4ef5-a071-604bd2c933a2" />

# Waste status

The next waste collection as a status tile: a circle with an icon, the waste type and the day ("Tomorrow"). The icon and
the colour follow what goes out: paper brown, GFT green, restafval, PMD, kitchen and garden waste blue.

It reads the sensor of the [Afvalbeheer](https://github.com/pippyn/Home-Assistant-Sensor-Afvalbeheer) integration that
holds the next collection, such as `sensor.limburg_net_eerstvolgende`, through its attributes `Upcoming_day` and
`Upcoming_waste_types`. Use the tile as often as you like, on any size from 1 x 1 to 4 x 2.

Everything is set on the tile itself, in the layout's inspector, without a build:

- **Entity**: the sensor with the next collection. Only sensors are offered.
- **Tint the tile**: on, the whole tile takes the colour of the waste type. Off, the tile stays plain and only the
  circle and the icon are coloured.
- **Show the waste type**: the waste type above the day. Off, only the icon and the day.
- **Text size**: Normal, Large or Extra large. A long text still steps down a size to fit.
- **Colours per waste type** (folded away): the colour of paper, GFT and the rest group. Brown, blue, green, orange,
  yellow, red, purple or grey.

## Set up

1. In Tessera, open **Plugins**, **Add with a link**, and paste the link of this repository. Add the plugin to a screen
   and build it once.
2. In **Layout**, place a **Next collection** tile and choose the sensor in the inspector.

## Good to know

- The waste type is found in the text of `Upcoming_waste_types`, in capitals or not: `papier` is paper, `gft` is GFT,
  and `restafval`, `pmd`, `keukenafval` and `tuinafval` are the rest group. Any other text gets a grey bin. When a text
  holds more than one, the one that comes first counts.
- The day is `Upcoming_day` as the integration gives it; without it the tile shows the sensor's state.
- The screen has no brown card. With **Tint the tile** on, paper takes the orange card, which is a deep brownish orange in
  the dark look; the circle and the icon of an untinted tile are a real brown.
- The integration names its attributes with capitals, which a tile's `attributes` does not take, so the tile reads them
  through `fields` with a path.
