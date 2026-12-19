from flask import Flask, request, jsonify
import firebase_admin
from firebase_admin import credentials
from firebase_admin import db
import time
import re

# --- Parte de Firebase ---
# Asegúrate de que el archivo de credenciales esté en la misma carpeta
cred = credentials.Certificate("proyectopst-6e089-firebase-adminsdk-fbsvc-7d83ea0a64.json")
firebase_admin.initialize_app(cred, {
    'databaseURL': 'https://proyectopst-6e089-default-rtdb.firebaseio.com/'
})
ref = db.reference('calidad_aire/sensores')

def enviar_medicion(sensor_id, co_valor, pm25_valor, rssi_valor):
    nueva_medicion = {
        'timestamp': int(time.time()),
        'sensor_id': sensor_id,
        'mediciones': {
            # Se usan las unidades correctas según tu documentación
            'co': {'valor': co_valor, 'unidad': 'índice relativo de ppm'},
            'pm2_5': {'valor': pm25_valor, 'unidad': 'índice de calidad'},
            'rssi': {'valor': rssi_valor, 'unidad': 'dBm'}
        }
    }
    ref.push(nueva_medicion)
    print(f"Datos del sensor {sensor_id} enviados a Firebase.")
    print(f"Valores enviados: CO={co_valor}, PM2.5={pm25_valor}, RSSI={rssi_valor}")

# --- Parte del Servidor Web ---
app = Flask(__name__)

# La ruta y puerto que coinciden con tu ESP32
@app.route('/ingest', methods=['POST'])
def recibir_datos():
    try:
        # El ESP32 envía un JSON, así que lo recibimos como tal
        datos_json = request.json
        print(f"Datos recibidos: {datos_json}")
        
        # Extrae los valores usando las claves del JSON enviado por el ESP32
        co_valor = datos_json.get('co_idx')
        pm25_valor = datos_json.get('aq_idx')
        rssi_valor = datos_json.get('rssi')
        
        # Asigna una ID de sensor fija
        sensor_id = "sensor_01" 
        
        # Verifica que las claves existan antes de llamar a la función
        if co_valor is not None and pm25_valor is not None and rssi_valor is not None:
            enviar_medicion(sensor_id, co_valor, pm25_valor, rssi_valor)
            return jsonify({"mensaje": "Datos recibidos y enviados a Firebase"}), 200
        else:
            return jsonify({"error": "Claves de datos JSON incorrectas"}), 400

    except Exception as e:
        return jsonify({"error": f"Error del servidor: {str(e)}"}), 500

if __name__ == '__main__':
    app.run(host='0.0.0.0', port=8000)