# Nuts — Screenshots

Captured from real Rev C boards on firmware 1.0.6. Unless noted, two boards with AQR113C modules were joined by about 70 ft (21 m) of mixed patch cables with couplers between them: a deliberately rough cable, which still ran 10G without an error.

The network addresses in the terminal's Home and Settings screens are replaced by example ones, the module's serial number is blanked out, and `help` is cut before its debug commands. The window frames are drawn on.

## Flipper Zero

| | | |
|---|---|---|
| ![Home](img/flipper-home.png)<br>**Home**, with the module in the cage | ![Run 1](img/flipper-run1.png)<br>**Run 1**, the single tests | ![Run All](img/flipper-runall.png)<br>**Run All**, summary of all results |
| ![Link](img/flipper-link.png)<br>**Link** at 10G | ![SNR margin](img/flipper-snr.png)<br>**Link**, SNR margin of each pair | ![Skew](img/flipper-skew.png)<br>**Link**, delay between the pairs |
| ![TDR](img/flipper-tdr.png)<br>**TDR**, verdict and length of each pair | ![TDR waveforms](img/flipper-waveform.png)<br>**TDR**, echoes of all four pairs | ![TDR waveform of one pair](img/flipper-waveform-pair.png)<br>**TDR**, one pair enlarged; the smaller echoes on the way come from couplers, plugs and the cables themselves |
| ![BER](img/flipper-ber.png)<br>**BER**, bit errors on the live link | ![Decoder passes](img/flipper-decoder.png)<br>**BER**, how hard the 10G decoder worked | ![10G BERT](img/flipper-bert.png)<br>**10G BERT**, full wire speed both ways between two nuts |
| ![Crosstalk](img/flipper-crosstalk.png)<br>**Crosstalk** of the six pair combinations | ![Crosstalk table](img/flipper-crosstalk-table.png)<br>**Crosstalk**, the same as numbers (-dBm) | ![Noise](img/flipper-noise.png)<br>**Noise** the cable picks up |
| ![Ping](img/flipper-ping.png)<br>**Ping** (1G module, home router) | ![Watch](img/flipper-watch.png)<br>**Watch**, drops and errors over time | ![Remote](img/flipper-remote.png)<br>**Remote**, the far end for another nuts |

## Terminal menus (USB-C)

| | |
|---|---|
| ![Home](img/tui-home.png)<br>**Home** | ![Run 1](img/tui-run1.png)<br>**Run 1** |
| ![Run All](img/tui-runall.png)<br>**Run All**, summary | ![Link](img/tui-link.png)<br>**Link** |
| ![TDR](img/tui-tdr.png)<br>**TDR** | ![Crosstalk](img/tui-crosstalk.png)<br>**Crosstalk** |
| ![BER](img/tui-ber.png)<br>**BER** | ![Settings](img/tui-settings.png)<br>**Settings** |

## Command line (USB-C)

| | |
|---|---|
| ![help](img/cli-help.png)<br>`help` | ![sfp](img/cli-sfp.png)<br>`sfp` |
| ![tdr](img/cli-tdr.png)<br>`tdr` | ![ber](img/cli-ber.png)<br>`ber` |
