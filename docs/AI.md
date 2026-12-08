# AI locali di Decodius

Decodius funziona anche senza nulla di quanto segue. Sono parti facoltative, che girano sul tuo PC.
I pesi dei modelli non stanno in questo repository: si scaricano dalle pagine ufficiali.

| Parte | Modello | Download | Dove gira |
|---|---|---|---|
| Voce | [ZONOS3 Mini](https://huggingface.co/Zyphra/ZONOS3-Mini), voce italiana Lorenzo (Apache-2.0) | circa 1,1 GB | CPU con AVX2 |
| Decisioni | [T-Decision 2B](https://huggingface.co/zaharinea/T-Decision-1-2B-SystemOne-GGUF) (Apache-2.0, conversione GGUF di un utente) con llama.cpp b12966 | circa 2,2 GB | CPU, circa 2,7 GB di RAM |
| Cervello (facoltativo) | Spartacus: Qwen4-35B-A3B su scheda NVIDIA | 30,9 GB | GPU + CPU |

## Installazione (Windows)

```powershell
powershell -ExecutionPolicy Bypass -File setup_ai.ps1
```

Opzioni: `-SenzaVoce`, `-SenzaDecisioni`, `-ZonosZip <file>`, `-SpartacusUrl <url>`.
Tutto finisce in `%LOCALAPPDATA%\Decodius\Decodius`; i file di configurazione sostituiti restano con il
suffisso `.prima`.

**Motore della voce.** Lo script prende `zonos3-win-x64.zip` dalla release 1.38 di Decodius, che non è
ancora pubblicata. Fino ad allora si compila dai sorgenti di
[Zyphra/ZONOS3-Mini](https://github.com/Zyphra/ZONOS3-Mini) (commit `77a3baf`, cartella `servers/ggml`,
servono CMake, MSVC e Rust), si crea uno zip con `zonos3-server.exe`, le DLL `ggml*` e
`zonos/zonos_server.py`, e lo si passa con `-ZonosZip`.

## Modello di decisione

Non scrive testo: sceglie tra due risposte. Con `decodius_decision.txt` presente:

- i comandi a Decodium e le registrazioni a log partono solo se la frase è un ordine; se il modello non
  risponde, non partono. Fermare la trasmissione passa sempre;
- le frasi con "non", o che iniziano con "come", "che", "se" e simili, non fanno partire azioni;
- con il microfono sempre acceso, le frasi non rivolte a Decodius vengono scartate.

È un modello piccolo e **può sbagliare**: nelle prime prove, su frasi scritte e poche, ha accettato per
errore una frase su venti tra le azioni e una su dodici tra quelle di casa. Con `registro=si` le frasi
controllate (anche quelle ignorate) vengono scritte in `decodius_decision.log`.

## Pilota automatico

Dalla 1.38 non usa più il modello linguistico. Chiama i CQ ascoltati negli ultimi 45 secondi con queste
regole: mai stazioni già lavorate, prima i paesi nuovi, poi il segnale più forte. Non richiama la stessa
stazione per 10 minuti.

Legge il log di Decodium e quello di Decodius; altri log ADIF e un diverso `cty.dat` si indicano in
`%LOCALAPPDATA%\Decodius\Decodius\decodius_pilota.txt`:

```
log=C:\percorso\mio_log.adi
cty=C:\percorso\cty.dat
```

Se non trova `cty.dat` o nessun QSO a log, si ferma senza trasmettere.

## Spartacus come cervello (facoltativo)

Non c'è un'installazione automatica. Servono [PolyStrata](https://github.com/simplexai-labs/PolyStrata) e
`UD-Q3_K_XL` da [unsloth/Qwen4-35B-A3B-GGUF](https://huggingface.co/unsloth/Qwen4-35B-A3B-GGUF); le
impostazioni e le misure sono in [spartacus-ai](https://github.com/iu8lmc/spartacus-ai) (provato su
RTX 3060 Ti 8 GB). Con il server acceso:

```powershell
powershell -ExecutionPolicy Bypass -File setup_ai.ps1 -SenzaVoce -SenzaDecisioni -SpartacusUrl http://127.0.0.1:8090/v1
```

Va bene un server compatibile OpenAI che sappia chiamare gli strumenti. Nella nostra configurazione
Decodius parla con `spartacus_chat.py` sulla porta 8090. In `decodius_provider.txt` la riga `avvia=<script
PowerShell>` fa partire il server se è spento.

## Decodium sulla porta 8080

Se un altro programma occupa `127.0.0.1:8080` e Decodium risponde solo su IPv6, crea accanto a
`decodius.exe` il file `decodius_decodium.txt` con la riga `web_host=[::1]`.
