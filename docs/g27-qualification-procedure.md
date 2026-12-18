# Procédure de qualification G29 — USB/HID/FFB (DEV-08 / Gate G1)

> **PORTE HUMAINE — NON EXÉCUTÉE**
>
> Cette procédure est réservée au propriétaire. Les agents ne peuvent pas l'exécuter.
> Résultats à consigner dans `docs/evidence/DEV-08.md` avec date, SHA firmware, matériel et mesures réelles.
> Aucune preuve simulée ne peut remplacer les captures physiques.

---

## Prérequis

Avant toute connexion du G29 :

- [ ] Vérification VBUS 5 V sous charge sur le port USB natif de l'ESP32-S3 (GPIO19/20)
- [ ] Validation de la protection courant (fusible 1 A ou limiteur)
- [ ] Vérification de l'absence de réinjection de tension vers l'alimentation principale
- [ ] `firmware/diag-g29` compilé et flashé sur l'ESP32-S3 (build diag-g29, cible esp32s3)
- [ ] Console série ouverte à 115200 bauds sur UART0 (pont USB-UART, pas le port USB natif)
- [ ] G29 avec son alimentation originale (non activée pour l'instant)

**Arrêt physique accessible obligatoire.** Ne pas poser les mains sur le volant pendant les séquences FFB.

---

## 1. Identification USB passive

### 1a. Connexion initiale sans alimentation FFB

1. Connecter le G29 en USB uniquement (alimentation Logitech NON branchée)
2. Dans la console : `1 status`
3. Vérifier la réponse :
   ```json
   {"kind":"response","req_id":1,"status":"OK","data":{"connected":true,...}}
   ```
4. Identifier le PID de démarrage (compatibilité) : `2 usb describe` → noter `pid`
   - PID attendu : `0xC294` (DFGT/compatible) ou `0xC24F` (natif G29)
   - **IMPORTANT** : Si PID = `0xC294`, le G29 démarre en mode de compatibilité. C'est attendu.
   - Si PID = autre chose : noter et arrêter, bloquer DEV-08.

> **Note sécurité :** Le firmware diag-g29 refuse C294 et C29A pour le profil de conduite.
> En mode diagnostic passif, il identifie mais n'effectue aucune sortie HID.

### 1b. Passage en mode natif (séquence de bascule)

> Cette étape est conditionnelle à l'accord du propriétaire et aux preuves d'identité G29.
> Le firmware `diag-g29` inclut désormais la commande `mode switch` pour la bascule sur banc isolé.

Références : `hid-lg4ff.c` (Linux) séquences `ext09_g29` `{0xf8, 0x09, 0x05, 0x01, ...}`
Séquence candidate implémentée (HYPOTHESIS — à confirmer via DEV-08) :
- CMD1 : `F8 0A 00 00 00 00 00`
- CMD2 : `F8 09 05 01 01 00 00`

Prérequis :
- [ ] Mode service actif (`service enter isolated`)
- [ ] G29 connecté en mode compat (PID `0xC294` confirmé par `usb describe`)
- [ ] `bcdDevice` = `0x1350` (valeur attendue G29 en mode compat — HYPOTHESIS)

Procédure :
```
1 service enter isolated
2 usb describe         # vérifier pid=0xC294 et bcd_device=0x1350
3 mode switch          # déclenche la séquence CMD1 → délai 50ms → CMD2
```

Surveiller les logs :
- `mode_switch_request` : `{ "accepted": true, "attempts": 1, "bcd_device": "0x1350", "g29_identified": true }`
- Attendre la déconnexion + réénumération (timeout 5 s)
- Log `usb_state` avec `observed_pid` = 49743 (`0xC24F`) et `mode_switch` = `done`
- Si `mode_switch_rejected` : raison `not_in_service_mode`, `not_compat_mode` ou `unknown`
- Si échec : `mode_switch` = `failed` dans le log `usb_state`, tenter à nouveau (max 3 fois)

> **Interverrouillages de sécurité :**
> - La commande `mode switch` est refusée si le mode service n'est pas actif.
> - La commande est refusée si le périphérique n'est pas en mode compat (PID ≠ 0xC294).
> - Maximum 3 tentatives de bascule (anti-boucle).
> - Timeout 5 s sur l'attente de réénumération vers C24F.
> - En cas d'échec définitif : `mode_switch` = `failed` et aucun réarmement automatique.

---

## 2. Capture des descripteurs HID

### 2a. Mode service et description

```
1 service enter isolated
2 usb describe
```

Vérifier :
- [ ] `vid` = 1133 (0x046D Logitech)
- [ ] `pid` = 49819 (0xC24F G29 natif) — ou noter la valeur si mode compatible
- [ ] `report_descriptor_hex` non vide (> 0 octets)
- [ ] `interface` = numéro d'interface HID (noter la valeur)
- [ ] `packet_bytes` = taille de rapport HID (noter : attendu ≤ 64)

**Sauvegarder le hex complet** du descripteur dans `docs/evidence/DEV-08.md`.

### 2b. Analyse du descripteur

Le descripteur brut permet de confirmer :
- Taille du rapport (attendu 11 ou 12 octets)
- Report ID (présent ou absent)
- Usages HID pour chaque axe et bouton
- Domaines de valeurs (min/max)

Outils suggérés (hors scope firmware) : `usbhid-dump + hidrd` ou analyseur en ligne.

---

## 3. Capture des rapports HID bruts

### 3a. Démarrer la capture

```
3 capture usb 5
```

Capturer 5 secondes de données. Observer : `{"capturing":true}`

### 3b. Positions à capturer

Pendant la capture, effectuer dans l'ordre :

| Étape | Action                           | Données attendues                 |
|------:|----------------------------------|-----------------------------------|
| 1     | Volant centré, pédales relâchées | Steering ≈ 0x2000, pédales ≈ 0xFF|
| 2     | Volant en butée gauche           | Steering = 0x0000                 |
| 3     | Volant en butée droite           | Steering = 0x3FFF                 |
| 4     | Accélérateur enfoncé à fond      | Accélérateur = 0x00               |
| 5     | Frein enfoncé à fond             | Frein = 0x00                      |
| 6     | Embrayage enfoncé à fond         | Embrayage = 0x00                  |
| 7     | D-pad gauche                     | Hat ≠ 8                           |
| 8     | Chaque bouton 1 par 1            | Bit correspondant = 1             |
| 9     | Chaque rapport levier 1..6, R   | Bits levier correspondants        |
| 10    | Palettes gauche et droite        | Bits palette correspondants       |

> **Hypothèses à confirmer :**
> - Pédales inversées (255 = relâchée, 0 = enfoncée) ou directes ?
> - Steering : centre = 0x2000 (8192) ou 0x1FFF ?
> - Hat centre = 8 ou 15 ?

### 3c. Exporter et analyser

Les données brutes apparaissent dans les logs console après `usb axes`.
Consigner chaque rapport dans `docs/evidence/DEV-08.md`.

---

## 4. Qualification FFB (étape distincte, prérequis : G29 identifié en mode natif)

> **UNIQUEMENT après validation des étapes 1-3 et accord propriétaire.**

### 4a. Prérequis

- [ ] G29 identifié en mode natif (PID 0xC24F)
- [ ] Alimentation originale Logitech G29 connectée
- [ ] Mains hors du volant
- [ ] Arrêt physique accessible
- [ ] Firmware de qualification FFB distinct du diag-g29 passif

### 4b. Vérifications FFB minimales

1. **Autocenter OFF** : vérifier que le volant ne se recentre pas automatiquement
2. **Plage 270°** : vérifier la limitation physique de rotation
3. **Force nulle** : vérifier `constant_force(0)` → aucun couple ressenti
4. **Force positive** : niveau 10, puis 20, puis 50 — noter le ressenti et vérifier l'arrêt
5. **stop_all** : vérifier que le couple s'annule immédiatement
6. **Reconnexion** : débrancher puis rebrancher l'USB → arrêt FFB, nouvelle epoch

> **Plafond initial Umax = 0.05.** Ne pas dépasser 0.15 avant validation banc complète.

### 4c. Test d'arrêt prioritaire

1. Appliquer une force constante niveau 20
2. Envoyer stop_all
3. Mesurer le délai entre la commande et l'arrêt ressenti (< 100 ms attendu)
4. Vérifier l'absence de relance automatique après stop

---

## 5. Consignation des preuves

Documenter dans `docs/evidence/DEV-08.md` :

```markdown
# Preuve DEV-08 — Qualification G29

Date : 
Opérateur : 
Matériel : ESP32-S3 N16R8 (révision : ___)
Firmware SHA : 
Configuration : diag-g29 passif / qualification FFB

## Étape 1 : Identification USB
- PID initial : 
- PID après bascule : 
- Descripteur hex (tronqué) : 

## Étape 2 : Descripteur
- Taille rapport : ___ octets
- Report ID : oui/non, valeur : 
- Usages confirmés : steering, accélérateur, frein, embrayage, hat, boutons 1..11, levier 1..4, palettes

## Étape 3 : Captures
- Steering butée gauche : 0x____
- Steering butée droite : 0x____
- Pédale enfoncée : 0x____ (inverted : oui/non)
- Hat centre : 0x____
- Boutons testés : [liste]
- Anomalies : 

## Étape 4 : FFB
- Autocenter OFF : OK/FAIL
- Plage 270° : OK/FAIL (mesurée : ___ °)
- stop_all délai : ___ ms
- Anomalies : 

## Décision propriétaire
- [ ] GO qualifié pour usage conduite (ouvrir Gate G1)
- [ ] BLOQUER — anomalie : ___
```

---

## 6. Après qualification

Si GO :
1. Mettre à jour `components/g27_input/include/g27_input.hpp` avec les offsets réels
2. Mettre à jour les tests `g27_input_test.cpp` avec les fixtures réelles
3. Remplacer les `// HYPOTHESIS` par `// MEASURED DEV-08 date`
4. Ouvrir Gate G1 → déverrouilleage ARM/FFB conditionnel à ce SHA

---

## Références

| Document | Pertinence |
|----------|-----------|
| `docs/g27-migration.md` | Spécification migration complète |
| `docs/g27-button-mapping.md` | Proposition mappage boutons (à valider) |
| `firmware/diag-g29/` | Firmware de capture passif |
| `docs/usb-capture.md` | Procédure matérielle VBUS |
| `docs/force-feedback.md` | Modèle FFB et limites |
| `hardware/BOARD_PROFILE.md` | GPIO et alimentation S3 |
