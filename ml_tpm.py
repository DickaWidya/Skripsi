import joblib
import pandas as pd
import numpy as np
from sklearn.model_selection import train_test_split
from sklearn.metrics import r2_score, mean_absolute_error, mean_squared_error
from sklearn.pipeline import Pipeline
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import RobustScaler, PowerTransformer
from sklearn.feature_selection import SelectKBest, f_regression
from xgboost import XGBRegressor
import warnings
import matplotlib.pyplot as plt
import pickle

warnings.filterwarnings("ignore")
np.random.seed(42)

# Load dataset (3000 sample untuk percepatan)
df = pd.read_csv("dataset_10000_final.csv").head(3000)

# Drop kolom kategorikal
drop_cols = ['Jenis Infus', 'Makro']
df = df.drop(columns=[col for col in drop_cols if col in df.columns])

# Definisikan fitur dan target
target_col = 'Tetes per Menit (TPM)'
y = df[target_col]
X = df.drop(columns=[target_col])

# Split data (stratify untuk regresi via binning qcut)
strat_bins = pd.qcut(y, q=5, duplicates='drop')
x_train, x_test, y_train, y_test = train_test_split(
    X, y, test_size=0.2, random_state=42, stratify=strat_bins
)

# Preprocessing numerik
numeric_features = x_train.select_dtypes(include=['int64', 'float64']).columns
numeric_transformer = Pipeline(steps=[
    ('scaler', RobustScaler()),
    ('power', PowerTransformer(method='yeo-johnson'))
])

preprocessor = ColumnTransformer(transformers=[
    ('num', numeric_transformer, numeric_features)
])

# Buat pipeline model
model_pipeline = Pipeline(steps=[
    ('preprocessor', preprocessor),
    ('selector', SelectKBest(score_func=f_regression, k='all')),
    ('model', XGBRegressor(
        random_state=42,
        objective='reg:squarederror',
        n_estimators=50,
        max_depth=6,
        learning_rate=0.1
    ))
])

# Train model
model_pipeline.fit(x_train, y_train)

# Prediksi dan evaluasi
y_pred = model_pipeline.predict(x_test)

r2 = r2_score(y_test, y_pred)
mae = mean_absolute_error(y_test, y_pred)
rmse = np.sqrt(mean_squared_error(y_test, y_pred))

print(f"Test R2 Score : {r2:.4f}")
print(f"Test MAE      : {mae:.4f}")
print(f"Test RMSE     : {rmse:.4f}")

# =========================
# VISUALISASI HASIL PREDIKSI
# =========================

# 1) Scatter: Actual vs Predicted + garis ideal y=x
plt.figure()
plt.scatter(y_test, y_pred, alpha=0.6)
min_val = min(y_test.min(), y_pred.min())
max_val = max(y_test.max(), y_pred.max())
plt.plot([min_val, max_val], [min_val, max_val])  # garis ideal
plt.xlabel("Actual TPM")
plt.ylabel("Predicted TPM")
plt.title("Actual vs Predicted (TPM)")
plt.grid(True, alpha=0.3)
plt.show()

# 2) Residual plot: residual vs predicted
residuals = y_test - y_pred
plt.figure()
plt.scatter(y_pred, residuals, alpha=0.6)
plt.axhline(0)
plt.xlabel("Predicted TPM")
plt.ylabel("Residual (Actual - Predicted)")
plt.title("Residual Plot")
plt.grid(True, alpha=0.3)
plt.show()

# 3) Histogram residual
plt.figure()
plt.hist(residuals, bins=30, alpha=0.8)
plt.xlabel("Residual (Actual - Predicted)")
plt.ylabel("Frequency")
plt.title("Residual Distribution")
plt.grid(True, alpha=0.3)
plt.show()

sample_n = min(100, len(y_test))
idx = np.random.choice(len(y_test), size=sample_n, replace=False)
y_test_sample = y_test.iloc[idx].reset_index(drop=True)
y_pred_sample = pd.Series(y_pred).iloc[idx].reset_index(drop=True)

plt.figure()
plt.plot(y_test_sample.values, label="Actual")
plt.plot(y_pred_sample.values, label="Predicted")
plt.xlabel("Sample Index")
plt.ylabel("TPM")
plt.title(f"Actual vs Predicted (Sample {sample_n} data)")
plt.grid(True, alpha=0.3)
plt.legend()
plt.show()


#Simpan model
joblib.dump(model_pipeline, "xgboost_infusion_model.pkl")

# Simpan feature names (optional)
with open("feature_columns.pkl", "wb") as f:
    pickle.dump(list(x_train.columns), f)

print("Model telah disimpan sebagai 'xgboost_infusion_model.pkl'")