# RESCUE — Main Control Flow

```mermaid
flowchart TD
    A[Start monitoring loop] --> B[Read RAM/CPU/Swap every 2s]
    B --> C{RAM > 90%?}
    C -- No --> B
    C -- Yes --> D[Predict RAM in +20s]
    D --> E{Predicted > 97%?}
    E -- No --> B
    E -- Yes --> F[Score running processes]
    F --> G[Select lowest-priority, inactive process]
    G --> H[Notify user - Level 1]
    H --> I[Wait 10s, re-check trend]
    I --> J{RAM still rising?}
    J -- No --> B
    J -- Yes --> K[Suspend selected app - Level 2]
    K --> L{RAM > 99%?}
    L -- No --> B
    L --> M{App is critical/whitelisted?}
    M -- Yes --> N[Prompt user for confirmation - Level 4]
    M -- No --> O[Save state if supported, then close - Level 3]
    N --> P{User confirms?}
    P -- Yes --> O
    P -- No --> B
    O --> B
```

## Module Architecture

```mermaid
graph TD
    M[Resource Monitor<br/>polls /proc every 2s] -->|metrics stream| P[Prediction Engine<br/>moving avg + linear regression]
    P -->|risk score + ETA| D[Decision Engine<br/>scoring + priority rules]
    D -->|target + action| A[Action Manager<br/>notify → suspend → close]
    A -->|events| EB[Event Bus<br/>in-process ring buffer]
    EB -->|callbacks| M
    EB -->|callbacks| P
    EB -->|callbacks| D
    EB -->|callbacks| A
    C[Config Loader<br/>TOML via tomlc99] --> M
    C --> D
    L[Leak Detector<br/>RSS growth monitor] --> EB
```

## Action Escalation Levels

| Level | Action | Condition | Reversible? |
|-------|--------|-----------|-------------|
| 1 | Notify user | RAM > 90% AND predicted > 97% | Yes (no-op) |
| 2 | Suspend (SIGSTOP) | Trend still rising after 10s | Yes (SIGCONT) |
| 3 | Close (SIGTERM → SIGKILL) | RAM > 99% AND not protected | Partial (save state attempt) |
| 4 | Confirm then close | RAM > 99% AND process is protected | Yes (user cancels) |
