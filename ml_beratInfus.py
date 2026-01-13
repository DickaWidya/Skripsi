import pandas as pd
import numpy as np
from sklearn.model_selection import train_test_split
from sklearn.ensemble import RandomForestClassifier
from sklearn.metrics import classification_report, accuracy_score, confusion_matrix
import joblib
import matplotlib.pyplot as plt

np.random.seed(42)


def plot_confusion_matrix(cm, labels, title):
    """Confusion Matrix heatmap tanpa seaborn."""
    plt.figure()
    plt.imshow(cm, interpolation="nearest")
    plt.title(title)
    plt.colorbar()
    tick_marks = np.arange(len(labels))
    plt.xticks(tick_marks, labels, rotation=45, ha="right")
    plt.yticks(tick_marks, labels)

    # Tulis angka di tiap sel
    thresh = cm.max() / 2.0 if cm.max() != 0 else 0.5
    for i in range(cm.shape[0]):
        for j in range(cm.shape[1]):
            plt.text(
                j, i, format(cm[i, j], "d"),
                ha="center", va="center",
                color="white" if cm[i, j] > thresh else "black"
            )

    plt.ylabel("Actual")
    plt.xlabel("Predicted")
    plt.tight_layout()
    plt.show()


def plot_recall_per_class(report_dict, labels, title):
    """Bar chart recall per kelas (anggap recall = 'akurasi per kelas' dari sisi actual)."""
    recalls = []
    for lab in labels:
        lab_str = str(lab)
        recalls.append(report_dict[lab_str]["recall"] if lab_str in report_dict else 0.0)

    plt.figure()
    plt.bar([str(l) for l in labels], recalls)
    plt.ylim(0, 1.0)
    plt.title(title)
    plt.xlabel("Class")
    plt.ylabel("Recall")
    plt.grid(True, alpha=0.3)
    plt.tight_layout()
    plt.show()


def plot_actual_vs_pred(y_test, y_pred, title, sample_n=200):
    """Plot sederhana untuk lihat pola prediksi vs actual (sampling biar tidak penuh)."""
    y_test_s = pd.Series(y_test).reset_index(drop=True)
    y_pred_s = pd.Series(y_pred).reset_index(drop=True)

    n = min(sample_n, len(y_test_s))
    idx = np.random.choice(len(y_test_s), size=n, replace=False)

    plt.figure()
    plt.plot(y_test_s.iloc[idx].values, label="Actual")
    plt.plot(y_pred_s.iloc[idx].values, label="Predicted")
    plt.title(title)
    plt.xlabel("Sample Index (random)")
    plt.ylabel("Class/Volume")
    plt.grid(True, alpha=0.3)
    plt.legend()
    plt.tight_layout()
    plt.show()


# =========================
# 1) DATASET PERTAMA
# =========================
df1 = pd.read_csv("dataset_berat_botol_infus_realistik_besar.csv")

X1 = df1[["Berat Total (g)"]]
y1 = df1["Volume (mL)"]

X1_train, X1_test, y1_train, y1_test = train_test_split(
    X1, y1, test_size=0.2, random_state=42
)


model1 = RandomForestClassifier(n_estimators=100, random_state=42)
model1.fit(X1_train, y1_train)


y1_pred = model1.predict(X1_test)

acc1 = accuracy_score(y1_test, y1_pred)
print("=== DATASET 1 ===")
print("Akurasi:", acc1)
print("Classification report:\n", classification_report(y1_test, y1_pred, digits=4))

labels1 = sorted(pd.Series(y1).unique())
cm1 = confusion_matrix(y1_test, y1_pred, labels=labels1)

# VISUALISASI
plot_confusion_matrix(cm1, labels1, f"Confusion Matrix - Dataset 1 (Acc={acc1:.4f})")

rep1 = classification_report(y1_test, y1_pred, digits=4, output_dict=True)
plot_recall_per_class(rep1, labels1, "Recall per Class - Dataset 1")

plot_actual_vs_pred(y1_test, y1_pred, "Actual vs Predicted (Sample) - Dataset 1", sample_n=200)


# =========================
# 2) DATASET KEDUA
# =========================
df2 = pd.read_csv("infusee_multiclass_custom_threshold.csv")

X2 = df2[["berat_total"]]
y2 = df2["label_volume"]

X2_train, X2_test, y2_train, y2_test = train_test_split(
    X2, y2,
    test_size=0.2,
    random_state=42,
    stratify=y2
)

model2 = RandomForestClassifier(
    n_estimators=800,
    max_depth=18,
    min_samples_split=6,
    min_samples_leaf=2,
    max_features=1.0,
    bootstrap=True,
    oob_score=True,
    class_weight="balanced",
    n_jobs=-1,
    random_state=42
)

model2.fit(X2_train, y2_train)

y2_pred = model2.predict(X2_test)

acc2 = accuracy_score(y2_test, y2_pred)
oob2 = getattr(model2, "oob_score_", None)

print("\n=== DATASET 2 ===")
print("Akurasi:", acc2)
print("OOB Score:", oob2)
print("Classification Report:\n", classification_report(y2_test, y2_pred, digits=4))

labels2 = sorted(pd.Series(y2).unique())
cm2 = confusion_matrix(y2_test, y2_pred, labels=labels2)

# VISUALISASI
oob_text = "None" if oob2 is None else f"{oob2:.4f}"
plot_confusion_matrix(cm2, labels2, f"Confusion Matrix - Dataset 2 (Acc={acc2:.4f}, OOB={oob_text})")

rep2 = classification_report(y2_test, y2_pred, digits=4, output_dict=True)
plot_recall_per_class(rep2, labels2, "Recall per Class - Dataset 2")

plot_actual_vs_pred(y2_test, y2_pred, "Actual vs Predicted (Sample) - Dataset 2", sample_n=200)


# =========================
# Fungsi prediksi & simpan model (dataset 2)
# =========================
def prediksi_volume_fix(berat_total):
    return int(model2.predict([[float(berat_total)]])[0])

print("Contoh prediksi (1000):", prediksi_volume_fix(1000))

joblib.dump(model2, "model_volume.pkl")
print("Model tersimpan: model_volume.pkl")
